set -e
PATH=/bin:/usr/bin:/usr/local/bin
export PATH
cd /usr/root
echo GUEST_GRADERS_BEGIN
gcc -o testlab2 testlab2.c
gcc -o iam iam.c
gcc -o whoami whoami.c
gcc -o boundary boundary.c
./testlab2
/bin/sh ./testlab2.sh
./boundary
sync
echo GUEST_GRADERS_END
