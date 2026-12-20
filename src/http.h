#ifndef HTTP_H
#define HTTP_H

/* Directory of static assets. Returns 0 on success, -1 if the path is unusable. */
int http_set_data_dir(const char *dir);

/* Listen port, used for Host and Origin checks. */
void http_set_port(int port);

/* Handle one accepted client socket, then close it. */
void http_handle(int fd);

#endif
