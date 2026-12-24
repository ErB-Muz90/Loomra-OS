// pam_wildos_phone: an administrator prompt approved on the linked phone.
//
// Loomra OS's permission prompt runs a second polkit session beside the one
// that takes the password or finger, and answers this module's question
// with "y"; the password session answers it with nothing and carries on
// as before. In a terminal (pkexec's text agent) the same question can be
// answered by typing y, while that prompt is running in the session.
// Anything else returns PAM_IGNORE and the stack runs
// exactly as without this module.
//
// The check itself is wildos-link-approve's, run as root: it makes the
// request, carries it to the phone through the user's phone link and
// checks the phone's signature against the key in
// /etc/wildos/link-approvers. The words the phone shows are fixed here,
// never taken from the answer: any program could drive polkit's helper and
// answer, and must not be able to dress up what is being approved. The
// prompt on the computer shows what the request is for.

#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <pwd.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#include <security/pam_ext.h>
#include <security/pam_modules.h>

#define LINK_APPROVE "/usr/libexec/wildos/wildos-link-approve"
#define APPROVERS "/etc/wildos/link-approvers"
// The exact question the Loomra OS prompt looks for.
#define QUESTION "Approve on your phone? Type y, or press Enter to use your password: "

// Loomra OS's permission prompt leaves this in the account's runtime folder
// once it is running. A prompt started before phone approvals came in an
// update does not know the question, would show it as a text box and never
// reach the fingerprint reader, so without the file nothing is asked.
static int prompt_knows_question(const struct passwd *pw)
{
    char path[128];
    struct stat st;

    snprintf(path, sizeof path, "/run/user/%u/wildos-phone-prompts", (unsigned)pw->pw_uid);
    return lstat(path, &st) == 0 && S_ISREG(st.st_mode) && st.st_uid == pw->pw_uid;
}

static int phone_set_up(const struct passwd *pw)
{
    char path[128];
    DIR *dir;
    struct dirent *entry;
    int found = 0;

    if (!pw || pw->pw_uid == 0 || access(LINK_APPROVE, X_OK) < 0 || !prompt_knows_question(pw))
        return 0;
    snprintf(path, sizeof path, APPROVERS "/%u", (unsigned)pw->pw_uid);
    dir = opendir(path);
    if (!dir)
        return 0;
    while (!found && (entry = readdir(dir))) {
        size_t len = strlen(entry->d_name);
        found = len > 4 && !strcmp(entry->d_name + len - 4, ".pub");
    }
    closedir(dir);
    return found;
}

// 0 approved, 1 refused, 2 not available.
static int ask_phone(const char *user)
{
    char host[64] = "this computer", title[160];
    pid_t pid;
    int status = 0;

    if (gethostname(host, sizeof host - 1) != 0)
        strcpy(host, "this computer");
    host[sizeof host - 1] = 0;
    snprintf(title, sizeof title, "Allow an administrator action on %s", host);

    pid = fork();
    if (pid < 0)
        return 2;
    if (pid == 0) {
        char *const args[] = { "wildos-link-approve", (char *)user, "admin", title,
                               "Shown on the computer's permission prompt", "Permission prompt", NULL };
        char *const env[] = { "PATH=/usr/bin:/bin", "LC_ALL=C.UTF-8", NULL };
        int null = open("/dev/null", O_RDWR);

        if (setresgid(0, 0, 0) < 0 || setresuid(0, 0, 0) < 0)
            _exit(2);
        if (null >= 0) {
            dup2(null, 0);
            dup2(null, 1);
            dup2(null, 2);
        }
        execve(LINK_APPROVE, args, env);
        _exit(2);
    }
    while (waitpid(pid, &status, 0) < 0) {
        if (errno != EINTR) {
            kill(pid, SIGTERM);
            return 2;
        }
    }
    return WIFEXITED(status) ? WEXITSTATUS(status) : 2;
}

PAM_EXTERN int pam_sm_authenticate(pam_handle_t *pamh, int flags, int argc, const char **argv)
{
    const char *user = NULL, *service = NULL;
    const void *token = NULL;
    char *answer = NULL;
    const struct passwd *pw;
    int result;

    (void)flags;
    (void)argc;
    (void)argv;

    // Permission prompts only: sudo has its own (pam_wildos_fingerprint),
    // and nothing else that shares common-auth gets this question.
    if (pam_get_item(pamh, PAM_SERVICE, (const void **)&service) != PAM_SUCCESS || !service || strcmp(service, "polkit-1"))
        return PAM_IGNORE;
    if (pam_get_item(pamh, PAM_AUTHTOK, &token) == PAM_SUCCESS && token)
        return PAM_IGNORE;
    if (pam_get_item(pamh, PAM_USER, (const void **)&user) != PAM_SUCCESS || !user || !*user || strchr(user, '/'))
        return PAM_IGNORE;
    pw = getpwnam(user);
    if (!phone_set_up(pw))
        return PAM_IGNORE;

    if (pam_prompt(pamh, PAM_PROMPT_ECHO_ON, &answer, "%s", QUESTION) != PAM_SUCCESS || !answer)
        return PAM_IGNORE;
    result = (answer[0] == 'y' || answer[0] == 'Y') && answer[1] == 0;
    free(answer);
    if (!result)
        return PAM_IGNORE;

    switch (ask_phone(user)) {
    case 0:
        return PAM_SUCCESS;
    case 1:
        pam_error(pamh, "Not approved on your phone.");
        return PAM_AUTH_ERR;
    default:
        // On to the password, as if the question had not been asked.
        pam_error(pamh, "Your phone is not in reach.");
        return PAM_IGNORE;
    }
}

PAM_EXTERN int pam_sm_setcred(pam_handle_t *pamh, int flags, int argc, const char **argv)
{
    (void)pamh;
    (void)flags;
    (void)argc;
    (void)argv;
    return PAM_IGNORE;
}
