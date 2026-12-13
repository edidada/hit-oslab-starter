/* Additional checks; the original supplied graders are run separately. */
#include <stdio.h>
#include <string.h>
#include <errno.h>
#define __LIBRARY__
#include <unistd.h>
_syscall1(int, iam, const char *, name)
_syscall2(int, whoami, char *, name, unsigned int, size)

#define CHECK(x) if (!(x)) { printf("BOUNDARY_FAIL line=%d\n", __LINE__); return 1; }
int main(void)
{
    char buffer[26];
    CHECK(iam("12345678901234567890123") == 23);
    memset(buffer, '!', sizeof(buffer));
    CHECK(whoami(buffer + 1, 23) == -1 && errno == EINVAL);
    CHECK(buffer[1] == '!' && buffer[24] == '!');
    CHECK(whoami(buffer + 1, 24) == 23);
    CHECK(buffer[0] == '!' && buffer[25] == '!' && buffer[24] == 0);
    CHECK(iam("123456789012345678901234") == -1 && errno == EINVAL);
    CHECK(whoami(buffer, sizeof(buffer)) == 23);
    CHECK(strcmp(buffer, "12345678901234567890123") == 0);
    CHECK(iam("") == 0);
    CHECK(whoami(buffer, 0) == -1 && errno == EINVAL);
    CHECK(whoami(buffer, 1) == 0 && buffer[0] == 0);
    puts("BOUNDARY_PASS");
    return 0;
}
