#include <stdio.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <syslog.h>


int main(int argc, char *argv[])
{
	openlog("writer", LOG_PID, LOG_USER);

	if (argc != 3){
		syslog(LOG_ERR, "Invalid arguments: expected 2, got %d", argc - 1);
		fprintf(stderr, "Usage: %s <writefile> <writestr>\n", argv[0]);
		closelog();
		return 1;
	}

	const char *writefile = argv[1];
	const char *writestr = argv[2];

	int fd = open(writefile, O_WRONLY | O_CREAT | O_TRUNC, 0644);
	if (fd == -1) {
		syslog(LOG_ERR, "Could not open %s: %s", writefile, strerror(errno));
		closelog();
		return 1;
	}

	syslog(LOG_DEBUG, "Writing %s to %s", writestr, writefile);

	size_t len = strlen(writestr);
	size_t done = 0;
	while (done < len) {
		ssize_t nr = write(fd, writestr + done, len - done);
		if (nr == -1) {
			if(errno == EINTR)
				continue;
			syslog(LOG_ERR, "Write to %s failed: %s", writefile, strerror(errno));
			close(fd);
			closelog();
			return 1;
		}
		done += nr;
	}

	if (close(fd) == -1) {
		syslog(LOG_ERR, "Close of %s failed:  %s", writefile, strerror(errno));
		closelog();
		return 1;
	}

	closelog();
	return 0;
}
