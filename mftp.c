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

  if (argc != 3) {
    fprintf(stderr, "invalid argv");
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

      printf("waiting command...\n");
      // コマンド入力を受け取る
      fgets(buffer, sizeof(buffer), stdin);
      if (strncmp(buffer, "quit", 4) == 0) {
        break;
      }

      // PUT コマンド
      if (strncmp(buffer, "put", 3) == 0) {
        char filename[1024];
        int count;

        if (sscanf(buffer, "put %s", filename) == 1) {
          //  printf("file opning...");
          FILE *fp = fopen(filename, "rb");
          char buf[1024];

          // fstat でファイルサイズを取ってくる
          struct stat file_stat;
          off_t filesize;
          stat(filename, &file_stat);
          filesize = file_stat.st_size;

          if (fp != NULL) {
            printf("send: %s\n", filename);
            // コマンドの送信処理
            fprintf(out, "put %s %ld\n", filename, (long)filesize);
            fflush(out);

            // ファイルの送信処理
            // 送信するバイトサイズを決める
            while ((count = fread(buffer, 1, 1024, fp)) > 0) {
              if (fwrite(buffer, 1, count, out) < 0) {
                fclose(fp);
                return -1;
              }
            }
            fflush(out);
            fclose(fp);
          } else {
            printf("Failed to open: %s\n", filename);
          }
        } else {
          printf("unexpected error in  sscanf");
        }
      } else if (strncmp(buffer, "get", 3) == 0) {
        // GET コマンド
        //  pathはそのままサーバー側で指定するのに使える文字列を想定
        char path[1024];
        if (sscanf(buffer, "get %s", path) == 1) {
          fprintf(out, "get %s\n", path);
          fflush(out);

          if (in != NULL && out != NULL) {
            char res_buf[1024];

            if (fgets(res_buf, sizeof(res_buf), in)) {
              long filesize = atol(res_buf);

              if (filesize == -1) {
                printf("File not found on server.\n");
                continue;
              }

              // filenameをpathから抽出する
              char *filename = strrchr(path, '/');
              if (filename != NULL) {
                filename++; // '/'の次の文字から始まる
              } else {
                filename = path; // '/'がない場合はpath全体を使用
              }

              FILE *fp = fopen(filename, "wb");
              if (fp == NULL) {
                printf("Failed to create file locally.\n");
                continue;
              }

              long count = filesize;
              char data_buf[1024];
              while (count > 0) {
                int read_size = count > 1024 ? 1024 : count;
                int n = fread(data_buf, 1, read_size, in);
                if (n <= 0)
                  break;
                fwrite(data_buf, 1, n, fp);
                count -= n;
              }
              fclose(fp);
              printf("GET success: %s (%ld bytes)\n", path, filesize);
            }
          }
        } else {
          printf("unexpected error in sscanf\n");
        }
      } else if (strncmp(buffer, "dir", 3) == 0) {
        // サーバー側のディレクトリ一覧を取得する
        fprintf(out, "dir\n");
        fflush(out);

        char buffer_dir[1024];
        // 最初に1行読み取る
        while (fgets(buffer_dir, 1024, in)) {
          int count;
          char **vec;

          buffer_dir[strcspn(buffer_dir, "\r\n")] = '\0';
          string_split(buffer_dir, ' ', &count, &vec);

          // コマンド判定
          if (strcmp(vec[0], "OK") == 0) {
            long filesize = atol(vec[1]);

            char data_buf[1024];

            while (filesize > 0) {
              int read_size = filesize > 1024 ? 1024 : filesize;
              int n = fread(data_buf, 1, read_size, in);
              fwrite(data_buf, 1, n, stdout);
              filesize -= n;
            }
            free_string_vector(count, vec);
            break;
          }
          free_string_vector(count, vec);
        }
      }
    }

  } else {
    fprintf(stderr, "Connection failed\n");
    return 1;
  }
  printf("exit");
  return 0;
 }
