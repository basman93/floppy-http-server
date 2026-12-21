#include "sha256.h"
#include "tmr.h"
#include "token.h"
#include "ini.h"
#include "module.h"
#include "http.h"
#include "floppy.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int fails;

static void expect(int cond, const char *msg)
{
    if (!cond) {
        fprintf(stderr, "FAIL %s\n", msg);
        fails++;
    }
}

static void test_sha256(void)
{
    char hex[65];

    sha256_hex((const unsigned char *)"", 0, hex);
    expect(strcmp(hex, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855") == 0,
           "sha256 empty");
    sha256_hex((const unsigned char *)"admin", 5, hex);
    expect(strcmp(hex, "8c6976e5b5410415bde908bd4dee15dfb167a9c873fc4bb8a81f6f2ab448a918") == 0,
           "sha256 admin");
    sha256_hex((const unsigned char *)"hallo123", 8, hex);
    expect(strcmp(hex, "f0c3cd6fc4b23eae95e39de1943792f62ccefd837158b69c63aebaf3041ed345") == 0,
           "sha256 hallo123");
}

static void test_names(void)
{
    expect(tmr_name_ok("blog") == 1, "name blog");
    expect(tmr_name_ok("a_b-1") == 1, "name mixed");
    expect(tmr_name_ok("") == 0, "name empty");
    expect(tmr_name_ok("12345678") == 0, "name too long");
    expect(tmr_name_ok("Blog") == 0, "name uppercase");
    expect(tmr_name_ok("a/b") == 0, "name slash");
}

static void test_tmr(void)
{
    char dir[] = "/tmp/floppy_tmr_XXXXXX";
    unsigned char *out = NULL;
    size_t len = 0;
    FILE *f;
    int is_new = 0;

    expect(mkdtemp(dir) != NULL, "tmr temp dir");
    expect(tmr_set_db_dir(dir) == 0, "tmr set dir");
    expect(tmr_is_new("scratch", &is_new) == 0 && is_new == 1, "tmr is new");
    expect(tmr_write("scratch", (const unsigned char *)"hello", 5) == 0, "tmr write");
    expect(tmr_read("scratch", &out, &len) == 0 && len == 5 && memcmp(out, "hello", 5) == 0,
           "tmr read");
    free(out);
    out = NULL;

    {
        char path[128];
        snprintf(path, sizeof path, "%s/scratch2.dat", dir);
        f = fopen(path, "wb");
        expect(f != NULL, "corrupt copy");
        if (f != NULL) {
            fwrite("xxxxx", 1, 5, f);
            fclose(f);
        }
    }
    expect(tmr_read("scratch", &out, &len) == 0 && len == 5 && memcmp(out, "hello", 5) == 0,
           "tmr heal");
    free(out);
    out = NULL;
    {
        char path[128];
        char buf[8];
        size_t n;
        snprintf(path, sizeof path, "%s/scratch2.dat", dir);
        f = fopen(path, "rb");
        expect(f != NULL, "healed copy exists");
        if (f != NULL) {
            n = fread(buf, 1, sizeof buf, f);
            fclose(f);
            expect(n == 5 && memcmp(buf, "hello", 5) == 0, "tmr read rewrites damaged copy");
        }
    }

    expect(tmr_delete("scratch") == 0, "tmr delete");
    expect(tmr_read("scratch", &out, &len) == 1, "tmr missing after delete");

    expect(tmr_write("scratch", (const unsigned char *)"hello", 5) == 0, "tmr rewrite");
    {
        char path[128];
        snprintf(path, sizeof path, "%s/scratch2.dat", dir);
        expect(unlink(path) == 0, "unlink copy 2");
        expect(symlink("/etc/passwd", path) == 0, "symlink copy 2");
    }
    expect(tmr_read("scratch", &out, &len) == 0 && len == 5 && memcmp(out, "hello", 5) == 0,
           "tmr ignore symlink copy");
    free(out);
    out = NULL;
    expect(tmr_delete("scratch") == 0, "tmr delete after symlink");

    expect(tmr_set_copies("scratch", 1) == 0, "tmr copies 1");
    expect(tmr_copies("scratch") == 1, "tmr copies lookup");
    expect(tmr_write("scratch", (const unsigned char *)"one", 3) == 0, "tmr write one");
    {
        char p1[128];
        char p2[128];
        char p3[128];
        snprintf(p1, sizeof p1, "%s/scratch1.dat", dir);
        snprintf(p2, sizeof p2, "%s/scratch2.dat", dir);
        snprintf(p3, sizeof p3, "%s/scratch3.dat", dir);
        f = fopen(p1, "rb");
        expect(f != NULL, "one copy exists");
        if (f != NULL) {
            fclose(f);
        }
        f = fopen(p2, "rb");
        expect(f == NULL, "copy 2 absent");
        if (f != NULL) {
            fclose(f);
        }
        f = fopen(p3, "rb");
        expect(f == NULL, "copy 3 absent");
        if (f != NULL) {
            fclose(f);
        }
    }
    expect(tmr_read("scratch", &out, &len) == 0 && len == 3 && memcmp(out, "one", 3) == 0,
           "tmr read one");
    free(out);
    expect(tmr_set_copies("scratch", 3) == 0, "tmr copies 3");
    expect(tmr_read("scratch", &out, &len) == 0 && len == 3 && memcmp(out, "one", 3) == 0,
           "tmr heal to three");
    free(out);
    {
        char p2[128];
        snprintf(p2, sizeof p2, "%s/scratch2.dat", dir);
        f = fopen(p2, "rb");
        expect(f != NULL, "copy 2 restored");
        if (f != NULL) {
            fclose(f);
        }
    }
    expect(tmr_delete("scratch") == 0, "tmr delete after copies");

    expect(tmr_set_copies("scratch", 3) == 0, "tmr copies 3 again");
    expect(tmr_write("scratch", (const unsigned char *)"keep-me", 7) == 0, "tmr write keep");
    expect(tmr_set_copies("scratch", 1) == 0, "tmr copies 1 leftover");
    expect(tmr_delete("scratch") == 0, "tmr delete leftovers");
    {
        char p1[128];
        char p2[128];
        char p3[128];
        snprintf(p1, sizeof p1, "%s/scratch1.dat", dir);
        snprintf(p2, sizeof p2, "%s/scratch2.dat", dir);
        snprintf(p3, sizeof p3, "%s/scratch3.dat", dir);
        f = fopen(p1, "rb");
        expect(f == NULL, "deleted copy 1");
        if (f != NULL) {
            fclose(f);
        }
        f = fopen(p2, "rb");
        expect(f == NULL, "deleted leftover copy 2");
        if (f != NULL) {
            fclose(f);
        }
        f = fopen(p3, "rb");
        expect(f == NULL, "deleted leftover copy 3");
        if (f != NULL) {
            fclose(f);
        }
    }
    expect(tmr_set_copies("scratch", 3) == 0, "tmr copies reset");
    expect(tmr_read("scratch", &out, &len) == 1, "tmr gone after leftover delete");

    {
        char cmd[160];
        snprintf(cmd, sizeof cmd, "rm -rf %s", dir);
        expect(system(cmd) == 0, "tmr cleanup");
    }
}

static void test_token(void)
{
    expect(token_set("blog", TOKEN_WRITE, "plain:admin") == 0, "token set plain");
    expect(token_required("blog", TOKEN_WRITE) == 1, "token write required");
    expect(token_required("blog", TOKEN_READ) == 0, "token read open");
    expect(token_allows("blog", TOKEN_WRITE, "admin") == 1, "token plain ok");
    expect(token_allows("blog", TOKEN_WRITE, "nope") == 0, "token plain bad");
    expect(token_set("blog", TOKEN_WRITE,
                     "sha256:8c6976e5b5410415bde908bd4dee15dfb167a9c873fc4bb8a81f6f2ab448a918") == 0,
           "token set sha256");
    expect(token_allows("blog", TOKEN_WRITE, "admin") == 1, "token sha256 ok");
    expect(token_set("blog", TOKEN_WRITE, "admin") != 0, "token missing prefix");
    expect(token_set("blog", TOKEN_WRITE, "") == 0, "token clear");
    expect(token_required("blog", TOKEN_WRITE) == 0, "token cleared");
}

static int write_file(const char *path, const char *text)
{
    FILE *f = fopen(path, "w");
    if (f == NULL) {
        return -1;
    }
    fputs(text, f);
    fclose(f);
    return 0;
}

static void test_ini(void)
{
    char dir[] = "/tmp/floppy_ini_XXXXXX";
    char path[128];
    int port = 1;
    int wsl = 1;
    char data[FLOPPY_PATH_MAX];
    char db[FLOPPY_PATH_MAX];

    expect(mkdtemp(dir) != NULL, "ini temp dir");
    snprintf(path, sizeof path, "%s/ok.conf", dir);
    expect(write_file(path,
                      "port=9090\n"
                      "data=data\n"
                      "db=db\n"
                      "wsl=0\n"
                      "hosts=stick.local\n"
                      "cross_site=0\n"
                      "db.blog.write=plain:admin\n"
                      "db.note.copies=1\n") == 0,
           "ini write ok");
    memcpy(data, "x", 2);
    memcpy(db, "y", 2);
    expect(ini_load(path, 1, &port, data, sizeof data, db, sizeof db, &wsl) == 0, "ini load ok");
    expect(port == 9090 && wsl == 0, "ini values");
    expect(strcmp(data, "data") == 0 && strcmp(db, "db") == 0, "ini paths");
    expect(token_required("blog", TOKEN_WRITE) == 1, "ini token loaded");
    expect(token_set("blog", TOKEN_WRITE, "") == 0, "ini token clear");
    expect(tmr_copies("note") == 1, "ini copies loaded");
    expect(tmr_copies("blog") == 3, "ini copies default");
    expect(tmr_set_copies("note", 3) == 0, "ini copies reset");
    expect(http_set_hosts("") == 0, "ini hosts reset");
    http_set_cross_site(0);

    snprintf(path, sizeof path, "%s/badhosts.conf", dir);
    write_file(path, "hosts=bad host\n");
    freopen("/dev/null", "w", stderr);
    expect(ini_load(path, 1, &port, data, sizeof data, db, sizeof db, &wsl) != 0,
           "ini reject bad hosts");
    freopen("/dev/stderr", "w", stderr);

    snprintf(path, sizeof path, "%s/section.conf", dir);
    write_file(path, "[db.blog]\nwrite=plain:admin\n");
    freopen("/dev/null", "w", stderr);
    expect(ini_load(path, 1, &port, data, sizeof data, db, sizeof db, &wsl) != 0,
           "ini reject section");
    freopen("/dev/stderr", "w", stderr);

    snprintf(path, sizeof path, "%s/badtok.conf", dir);
    write_file(path, "db.blog.write=admin\n");
    freopen("/dev/null", "w", stderr);
    expect(ini_load(path, 1, &port, data, sizeof data, db, sizeof db, &wsl) != 0,
           "ini reject bare token");
    freopen("/dev/stderr", "w", stderr);

    expect(ini_load("/tmp/floppy_ini_missing.conf", 0, &port, data, sizeof data,
                    db, sizeof db, &wsl) == 0,
           "ini missing optional");

    snprintf(path, sizeof path, "%s/unknown.conf", dir);
    write_file(path, "nope=1\n");
    freopen("/dev/null", "w", stderr);
    expect(ini_load(path, 1, &port, data, sizeof data, db, sizeof db, &wsl) != 0,
           "ini reject unknown");
    freopen("/dev/stderr", "w", stderr);

    snprintf(path, sizeof path, "%s/badcopies.conf", dir);
    write_file(path, "db.blog.copies=2\n");
    freopen("/dev/null", "w", stderr);
    expect(ini_load(path, 1, &port, data, sizeof data, db, sizeof db, &wsl) != 0,
           "ini reject copies 2");
    freopen("/dev/stderr", "w", stderr);

    {
        char cmd[160];
        snprintf(cmd, sizeof cmd, "rm -rf %s", dir);
        expect(system(cmd) == 0, "ini cleanup");
    }
}

static void test_module(void)
{
    char dir[] = "/tmp/floppy_mod_XXXXXX";
    char path[160];
    char conf[512];
    int port = 1;
    int wsl = 0;
    char data[FLOPPY_PATH_MAX];
    char db[FLOPPY_PATH_MAX];

    expect(mkdtemp(dir) != NULL, "module temp dir");
    snprintf(path, sizeof path, "%s/mod.conf", dir);
    snprintf(conf, sizeof conf,
             "module.echo=build/test/echo.mod\n"
             "echo.body=pong\n");
    expect(write_file(path, conf) == 0, "module write conf");
    memcpy(data, "data", 5);
    memcpy(db, "db", 3);
    expect(ini_load(path, 1, &port, data, sizeof data, db, sizeof db, &wsl) == 0,
           "module ini pass 1");
    expect(module_queued() == 1, "module queued");
    module_set_host(8080, data, db);
    expect(module_load_all() == 0, "module load");
    expect(ini_apply_modules(path) == 0, "module ini pass 2");
    expect(module_init_all() == 0, "module init");

    snprintf(path, sizeof path, "%s/badkey.conf", dir);
    write_file(path,
               "module.echo=build/test/echo.mod\n"
               "echo.nope=1\n");
    expect(ini_load(path, 1, &port, data, sizeof data, db, sizeof db, &wsl) == 0,
           "module bad key pass 1");
    module_set_host(8080, data, db);
    expect(module_load_all() == 0, "module reload");
    freopen("/dev/null", "w", stderr);
    expect(ini_apply_modules(path) != 0, "module reject bad key");
    freopen("/dev/stderr", "w", stderr);

    snprintf(path, sizeof path, "%s/missing.conf", dir);
    write_file(path, "module.echo=build/test/no-such.mod\n");
    expect(ini_load(path, 1, &port, data, sizeof data, db, sizeof db, &wsl) == 0,
           "module missing pass 1");
    freopen("/dev/null", "w", stderr);
    expect(module_load_all() != 0, "module missing lib");
    freopen("/dev/stderr", "w", stderr);
    module_reset();

    {
        char cmd[160];
        snprintf(cmd, sizeof cmd, "rm -rf %s", dir);
        expect(system(cmd) == 0, "module cleanup");
    }
}

int main(void)
{
    test_sha256();
    test_names();
    test_tmr();
    test_token();
    test_ini();
    test_module();
    if (fails != 0) {
        fprintf(stderr, "%d unit test(s) failed\n", fails);
        return 1;
    }
    puts("unit tests ok");
    return 0;
}
