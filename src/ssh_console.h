#ifndef USSR_SSH_CONSOLE_H
#define USSR_SSH_CONSOLE_H

/* The native sshd owns one interpreter for the life of an SSH connection. */
int ussr_ssh_console_start(void);
int ussr_ssh_console_eval(const char *source);
void ussr_ssh_console_stop(void);

#endif
