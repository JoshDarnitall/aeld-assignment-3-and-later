#include <syslog.h>
#include <sys/socket.h>
#include <netdb.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <string.h>
#include <stdlib.h>
#include <fcntl.h>
#include <stdio.h>
#include <errno.h>
#include <signal.h>

static volatile sig_atomic_t exit_requested = 0;
static void handle_signal(int sig) { (void)sig; exit_requested = 1;}

static int send_file(int connfd)
{
    int fd = open("/var/tmp/aesdsocketdata", O_RDONLY);
    if (fd == -1) { syslog(LOG_ERR, "open: %s", strerror(errno)); return -1; }

    char out[1024];
    ssize_t r;
    while ((r = read(fd, out, sizeof out)) > 0) {
        ssize_t sent = 0;
        while (sent < r) {
            ssize_t s = send(connfd, out + sent, r - sent, 0);
            if (s == -1) {
                syslog(LOG_ERR, "send: %s", strerror(errno));
                close(fd);
                return -1;
            }
            sent += s;
        }
    }
    close(fd);
    return (r == -1) ? -1 : 0;
}


static int append_packet(const char *data, size_t len)
{
    int fd = open("/var/tmp/aesdsocketdata", O_CREAT | O_APPEND | O_WRONLY, 0644);
    if (fd == -1) { syslog(LOG_ERR, "open: %s", strerror(errno)); return -1; }

    size_t done = 0;
    while (done < len) {
        ssize_t w = write(fd, data + done, len - done);
        if (w == -1) {
            if (errno == EINTR) continue;
            syslog(LOG_ERR, "write: %s", strerror(errno));
            close(fd);
            return -1;
        }
        done += (size_t)w;
    }
    close(fd);
    return 0;
}

static void handle_client(int connfd)
{
    char chunk[1024];
    char *buf = NULL;
    size_t used = 0;

    while (!exit_requested) {
        ssize_t n = recv(connfd, chunk, sizeof chunk, 0);
        if (n == 0) break;                    /* client closed */
        if (n < 0) {
            if (errno == EINTR) continue;     /* loop condition checks exit_requested */
            syslog(LOG_ERR, "recv: %s", strerror(errno));
            break;
        }
	char *tmp = realloc(buf, used + (size_t)n);
	if (tmp == NULL){
		syslog(LOG_ERR, "realloc failed, discarding packet");
		break;
	}
	buf = tmp;
        memcpy(buf + used, chunk, (size_t)n);
        used += (size_t)n;

        char *nl;
        while ((nl = memchr(buf, '\n', used)) != NULL) {
            size_t len = (size_t)(nl - buf) + 1;      /* packet incl. the newline */
            if (append_packet(buf, len) == 0)
                send_file(connfd);
            memmove(buf, buf + len, used - len);      /* keep leftover bytes */
            used -= len;
        }
    }
    free(buf);

}

int main (int argc, char *argv[]){
	openlog("aesdsocket", LOG_PID, LOG_USER);
	struct sigaction sa;
	memset(&sa, 0 , sizeof sa);
	sa.sa_handler = handle_signal;
	sigaction(SIGINT, &sa, NULL);
	sigaction(SIGTERM, &sa, NULL);

	struct addrinfo hints, *res = NULL;
	memset (&hints, 0, sizeof hints);
	hints.ai_family = AF_INET;
	hints.ai_socktype = SOCK_STREAM;
	hints.ai_flags = AI_PASSIVE;
	if(getaddrinfo(NULL, "9000", &hints, &res) !=0) {
		syslog(LOG_ERR, "getaddrinfo failed");
		return -1;
	}
	int sockfd = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
	if (sockfd == -1) {syslog(LOG_ERR, "socket: %s", strerror(errno)); freeaddrinfo(res); return -1; }
	
	int yes = 1;
	setsockopt(sockfd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof yes);

	if (bind(sockfd, res->ai_addr, res->ai_addrlen) == -1) {
		syslog(LOG_ERR, "bind: %s", strerror(errno));
		freeaddrinfo(res); close(sockfd); return -1;
	}
	freeaddrinfo(res);
	if (listen(sockfd, 10) == -1) {
		syslog(LOG_ERR, "listen: %s", strerror(errno));
		close(sockfd); return -1;
	}


	if (argc > 1 && strcmp(argv[1], "-d") == 0) {

		pid_t pid = fork();
   	        if (pid == -1) { syslog(LOG_ERR, "fork: %s", strerror(errno)); close(sockfd); return -1; }
   	        if (pid > 0) { _exit(0); }          /* parent: socket stays open in child */
   		 if (setsid() == -1) { 
			syslog(LOG_ERR, "setsid: %s", strerror(errno));
			close(sockfd);
			return -1;
		 }
   		 if (chdir("/") == -1) {
			syslog(LOG_ERR, "chdir: %s", strerror(errno));
			close(sockfd);
			return -1;
		 }
   		 int devnull = open("/dev/null", O_RDWR);
   		 if (devnull != -1) {
       			 dup2(devnull, STDIN_FILENO);
       			 dup2(devnull, STDOUT_FILENO);
       			 dup2(devnull, STDERR_FILENO);
      			  if (devnull > STDERR_FILENO) close(devnull);
    }
}


        while (!exit_requested) { 
		struct sockaddr_storage client;
		socklen_t len = sizeof client;
		int connfd = accept(sockfd, (struct sockaddr *)&client, &len);
		if (connfd == -1) {
			if (errno == EINTR) continue;
			syslog(LOG_ERR, "accept: %s", strerror(errno));
			continue;
		}
		char ip[INET_ADDRSTRLEN];
		struct sockaddr_in *c = (struct sockaddr_in *)&client;
		inet_ntop(AF_INET, &c->sin_addr, ip, sizeof ip);
		syslog(LOG_INFO, "Accepted connection from %s", ip);
		handle_client(connfd);
		syslog(LOG_INFO, "Closed connection from %s", ip);
		close(connfd);
	}
	syslog(LOG_INFO, "Caught signal, exiting");
	close(sockfd);
	unlink("/var/tmp/aesdsocketdata");
	closelog();
        return 0;
}
