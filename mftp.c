#include "coins-syspro.c"
#include "string.h"
#include <netdb.h>      /* getnameinfo() */
#include <netinet/in.h> /* struct sockaddr_in */
#include <stdio.h>
#include <stdlib.h>       /* exit() */
#include <string.h>       /* strlen() */
#include <sys/resource.h> /* wait4() */
#include <sys/socket.h>   /* socket() */
#include <sys/stat.h>
#include <sys/types.h> /* socket(), wait4() */
#include <sys/types.h>
#include <sys/wait.h> /* wait4() */
#include <unistd.h>   /* getpid(), gethostname() */

int main(int argc, char *argv[]) {
  int portno;
  int sock;
  int command_index = 4;

  if (argc != 3 &&
      (argc < 5 || strcmp(argv[3], "-c") != 0)) {
    fprintf(stderr, "usage: %s host port [-c command ...]\n", argv[0]);
    return 1;
  }

  portno = atoi(argv[2]);
  // argv[1]はホスト名
  sock = tcp_connect(argv[1], portno);
  FILE *in, *out;

  if (sock >= 0) {
    if (fdopen_sock(sock, &in, &out) < 0) {
      perror("fdopen_sock");
      close(sock);
      return (1);
    }
    printf("connection OK\n");

    while (1) {
      char buffer[1024];

      if (argc > 3) {
        if (command_index >= argc)
          break;
        if (snprintf(buffer, sizeof(buffer), "%s", argv[command_index++]) >=
            sizeof(buffer)) {
          fprintf(stderr, "command is too long\n");
          return 1;
        }
      } else {
        printf("waiting command...\n");
        // コマンド入力を受け取る
        if (fgets(buffer, sizeof(buffer), stdin) == NULL)
          break;
      }
      if (strncmp(buffer, "quit", 4) == 0) {
        break;
      }
      if (strcmp(buffer, "exit") == 0 || strcmp(buffer, "exit\n") == 0 ||
          strcmp(buffer, "exit\r\n") == 0) {
        printf("[send command] exit\n");
        fputs("exit\n", out);
        fflush(out);
        break;
      }

      // PUT コマンド
      if (strncmp(buffer, "put", 3) == 0 && buffer[3] == ' ') {
        char filename[1024];
        int count;

        if (sscanf(buffer, "put %1023s", filename) == 1) {
          //  printf("file opning...");
          FILE *fp = fopen(filename, "rb");

          if (fp != NULL) {
            // 実際に開いたファイルのファイル記述子からサイズを取得する
            struct stat file_stat;
            if (fstat(fileno(fp), &file_stat) < 0) {
              perror("fstat");
              fclose(fp);
              continue;
            }
            off_t filesize = file_stat.st_size;

            printf("send: %s\n", filename);
            // コマンドの送信処理
            printf("[send command] put %s %ld\n", filename, (long)filesize);
            fprintf(out, "put %s %ld\n", filename, (long)filesize);
            fflush(out);

            // ファイルの送信処理
            // 送信するバイトサイズを決める
            while ((count = fread(buffer, 1, 1024, fp)) > 0) {
              if (fwrite(buffer, 1, count, out) != (size_t)count) {
                fclose(fp);
                return -1;
              }
            }
            if (ferror(fp)) {
              fprintf(stderr, "Failed to read file: %s\n", filename);
              fclose(fp);
              return 1;
            }
            fflush(out);
            fclose(fp);

            char response[1024];
            if (fgets(response, sizeof(response), in) == NULL) {
              fprintf(stderr, "Failed to receive PUT response.\n");
              return 1;
            }

            chomp(response);
            if (strcmp(response, "ok") == 0) {
              printf("PUT success: %s (%ld bytes)\n", filename,
                     (long)filesize);
            } else if (strcmp(response, "failed") == 0) {
              fprintf(stderr, "PUT failed: %s\n", filename);
            } else {
              fprintf(stderr, "Unexpected PUT response: %s\n", response);
              return 1;
            }
          } else {
            fprintf(stderr, "Failed to open: %s\n", filename);
          }
        } else {
          fprintf(stderr, "unexpected error in sscanf\n");
        }
      } else if (strncmp(buffer, "get", 3) == 0 && buffer[3] == ' ') {
        // GET コマンド
        //  pathはそのままサーバー側で指定するのに使える文字列を想定
        char path[1024];
        if (sscanf(buffer, "get %1023s", path) == 1) {
          printf("[send command] get %s\n", path);
          fprintf(out, "get %s\n", path);
          fflush(out);

          if (in != NULL && out != NULL) {
            char res_buf[1024];

            if (fgets(res_buf, sizeof(res_buf), in)) {
              res_buf[strcspn(res_buf, "\r\n")] = '\0';
              printf("[receive header] %s\n", res_buf);
              long filesize = atol(res_buf);

              if (filesize == -1) {
                fprintf(stderr, "File not found on server.\n");
                continue;
              }

              // 最後の '/' の位置を使い、ファイル名のみを取り出す。
              // サーバ側のディレクトリ構造に関係なく、受信ファイルを
              // クライアント側のカレントディレクトリに保存する。
              char *filename = strrchr(path, '/');
              if (filename != NULL) {
                filename++; // '/'の次の文字から始まる
              } else {
                filename = path; // '/'がない場合はpath全体を使用
              }

              FILE *fp = fopen(filename, "wb");
              if (fp == NULL) {
                fprintf(stderr, "Failed to create local file: %s\n", filename);

                long remaining = filesize;
                char discard_buf[1024];
                while (remaining > 0) {
                  int read_size = remaining > 1024 ? 1024 : remaining;
                  int n = fread(discard_buf, 1, read_size, in);
                  if (n <= 0)
                    break;
                  remaining -= n;
                }
                if (remaining > 0) {
                  fprintf(stderr, "GET failed while discarding file data.\n");
                  return 1;
                }
                continue;
              }

              long count = filesize;
              char data_buf[1024];
              while (count > 0) {
                int read_size = count > 1024 ? 1024 : count;
                int n = fread(data_buf, 1, read_size, in);
                if (n <= 0)
                  break;
                if (fwrite(data_buf, 1, n, fp) != (size_t)n) {
                  fprintf(stderr, "Failed to write file: %s\n", filename);
                  fclose(fp);
                  return 1;
                }
                count -= n;
              }
              if (count > 0) {
                fprintf(stderr, "GET failed: incomplete data\n");
                fclose(fp);
                return 1;
              }
              fclose(fp);
              printf("GET success: %s (%ld bytes)\n", path, filesize);
            }
          }
        } else {
          fprintf(stderr, "unexpected error in sscanf\n");
        }
      } else if (strcmp(buffer, "dir") == 0 || strcmp(buffer, "dir\n") == 0) {
        // サーバー側のディレクトリ一覧を取得する
        printf("[send command] dir\n");
        fprintf(out, "dir\n");
        fflush(out);

        char buffer_dir[1024];
        // 最初に1行読み取る
        while (fgets(buffer_dir, 1024, in)) {
          int count;
          char **vec;

          buffer_dir[strcspn(buffer_dir, "\r\n")] = '\0';
          printf("[receive header] %s\n", buffer_dir);
          string_split(buffer_dir, ' ', &count, &vec);

          // コマンド判定
          if (count >= 1 && strcmp(vec[0], "Err") == 0) {
            fprintf(stderr, "DIR failed: %s\n", buffer_dir);
            free_string_vector(count, vec);
            break;
          }
          if (count == 2 && strcmp(vec[0], "OK") == 0) {
            long filesize = atol(vec[1]);

            char data_buf[1024];

            while (filesize > 0) {
              int read_size = filesize > 1024 ? 1024 : filesize;
              int n = fread(data_buf, 1, read_size, in);
              if (n <= 0)
                break;
              fwrite(data_buf, 1, n, stdout);
              filesize -= n;
            }
            if (filesize > 0) {
              fprintf(stderr, "DIR failed: incomplete data\n");
              free_string_vector(count, vec);
              return 1;
            }
            free_string_vector(count, vec);
            break;
          }
          free_string_vector(count, vec);
        }
      } else {
        fprintf(stderr, "Unknown command: %s", buffer);
        if (strchr(buffer, '\n') == NULL) {
          fputc('\n', stderr);
        }
      }
    }

  } else {
    fprintf(stderr, "Connection failed\n");
    return 1;
  }
  
  fclose(out);
  fclose(in);
  printf("exit");
  return 0;
 }
