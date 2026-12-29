/* Optional print/preview/PDF integration. Native PostScript remains usable
 * without any of these external programs. Never run a shell or document text. */
#include "oddtext.h"
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <ctype.h>
#include <sys/wait.h>
#include <signal.h>

/* Caller owns the returned private file and must unlink it. */
char *print_temp(Doc *doc, unsigned *warnings)
{
    char path[] = "/tmp/oddtext-print-XXXXXX";
    int fd = mkstemp(path), ok;
    FILE *out;
    if (fd < 0) {
        err("Cannot create print temporary file: %s", strerror(errno));
        return NULL;
    }
    out = fdopen(fd, "w");
    if (!out) {
        close(fd);
        unlink(path);
        err("Cannot open print temporary stream");
        return NULL;
    }
    ok = doc_postscript(doc, out, warnings);
    if (fclose(out) == EOF) {
        err("Cannot finish PostScript output");
        ok = 0;
    }
    if (!ok) {
        unlink(path);
        return NULL;
    }
    return xs(path);
}

/* A preference is a whitespace-separated argument vector, not shell code.
 * An exact %s argument is replaced with the temporary pathname; otherwise
 * append the pathname. Programs must retain it only until they exit. */
static char *print_args(const char *command,const char *path,char **argv)
{
    char *copy = xs(command), *p = copy;
    int count = 0, placeholder = 0;
    while (*p) {
        while (isspace((unsigned char)*p))
            p++;
        if (!*p)
            break;
        if (count >= 63) {
            err("Too many print command arguments");
            free(copy);
            return NULL;
        }
        argv[count++] = p;
        while (*p && !isspace((unsigned char)*p))
            p++;
        if (*p)
            *p++ = 0;
        if (!strcmp(argv[count-1], "%s")) {
            if (count == 1) {
                err("Print command must start with a program name");
                free(copy);
                return NULL;
            }
            argv[count-1] = (char *)path;
            placeholder = 1;
        }
    }
    if (!count) {
        err("No print command configured");
        free(copy);
        return NULL;
    }
    if (!placeholder)
        argv[count++] = (char *)path;
    argv[count] = NULL;
    return copy;
}

/* Keep printing and PDF conversion synchronous; their result is required
 * before reporting success or deleting an input/output file. */
int print_run(const char *command, const char *path, int output)
{
    char *argv[66],*copy=print_args(command,path,argv);
    int status;
    pid_t child,result;
    if(!copy)return 0;
    child = fork();
    if (!child) {
        int dev = open("/dev/null", O_RDWR);
        if (dev < 0 || dup2(dev, 0) < 0 || dup2(dev, 2) < 0 ||
                dup2(output >= 0 ? output : dev, 1) < 0)
            _exit(126);
        if (dev > 2)
            close(dev);
        if (output > 2)
            close(output);
        execvp(argv[0], argv);
        _exit(127);
    }
    if (child < 0) {
        err("Cannot start %s: %s", argv[0], strerror(errno));
        free(copy);
        return 0;
    }
    do {
        result = waitpid(child, &status, 0);
    } while (result < 0 && errno == EINTR);
    if (result != child || !WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        if (result == child && WIFEXITED(status) && WEXITSTATUS(status) == 127)
            err("Cannot run %s (not installed or not executable)", argv[0]);
        else
            err("Print command %s failed", argv[0]);
        free(copy);
        return 0;
    }
    free(copy);
    return 1;
}

/* A close-on-exec pipe reports launch failures immediately, without
 * waiting for the viewer to close. A detached helper owns the preview
 * file and reaps the viewer even after Oddtext itself has exited. */
static void launch_error(int fd,unsigned char code)
{
    ssize_t n;
    do {n=write(fd,&code,1);} while(n<0&&errno==EINTR);
    _exit(1);
}

/* Successful launch transfers ownership of path to the detached helper.
 * On failure the caller still owns it. No shell or terminal is inherited. */
int print_preview(const char *command,const char *path)
{
    char *argv[66],*copy=print_args(command,path,argv);
    int fds[2],status;
    unsigned char code=0;
    ssize_t n;
    pid_t child,worker,viewer,result;
    if(!copy)return 0;
    if(pipe(fds)<0) {
        err("Cannot create preview launch pipe: %s",strerror(errno));
        free(copy);return 0;
    }
    if(fcntl(fds[1],F_SETFD,FD_CLOEXEC)<0) {
        err("Cannot configure preview launch pipe: %s",strerror(errno));
        close(fds[0]);close(fds[1]);free(copy);return 0;
    }
    child=fork();
    if(child==0) {
        int dev;
        close(fds[0]);
        if(setsid()<0)launch_error(fds[1],1);
        /* Discard Oddtext's terminal signal handlers in the helper. */
        signal(SIGWINCH,SIG_DFL);signal(SIGTERM,SIG_DFL);
        signal(SIGHUP,SIG_DFL);signal(SIGINT,SIG_DFL);
        signal(SIGCHLD,SIG_DFL);
        dev=open("/dev/null",O_RDWR);
        if(dev<0||dup2(dev,0)<0||dup2(dev,1)<0||dup2(dev,2)<0)
            launch_error(fds[1],1);
        if(dev>2)close(dev);
        worker=fork();
        if(worker<0)launch_error(fds[1],2);
        if(worker>0)_exit(0);
        viewer=fork();
        if(viewer<0) {unlink(path);launch_error(fds[1],2);}
        if(viewer==0) {
            execvp(argv[0],argv);
            launch_error(fds[1],3);
        }
        close(fds[1]);
        /* Keep the snapshot available for the viewer's entire lifetime. */
        do {result=waitpid(viewer,&status,0);} while(result<0&&errno==EINTR);
        unlink(path);
        _exit(0);
    }
    close(fds[1]);
    if(child<0) {
        err("Cannot start preview: %s",strerror(errno));
        close(fds[0]);free(copy);return 0;
    }
    do {result=waitpid(child,&status,0);} while(result<0&&errno==EINTR);
    do {n=read(fds[0],&code,1);} while(n<0&&errno==EINTR);
    close(fds[0]);
    if(n!=0||result!=child||!WIFEXITED(status)||WEXITSTATUS(status)!=0) {
        if(code==3)err("Cannot run %s (not installed or not executable)",argv[0]);
        else err("Cannot start preview command %s",argv[0]);
        free(copy);return 0;
    }
    free(copy);
    return 1;
}

/* Stream the optional Ghostscript conversion to a caller-owned descriptor. */
int doc_pdf(Doc *doc, int fd, unsigned *warnings)
{
    char *path = print_temp(doc, warnings);
    int ok;
    if (!path)
        return 0;
    ok = print_run("ps2pdf %s -", path, fd);
    unlink(path);
    free(path);
    return ok;
}
