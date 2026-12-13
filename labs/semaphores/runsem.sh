set -e
PATH=/bin:/usr/bin:/usr/local/bin
export PATH
cd /usr/root
echo SEMAPHORE_BEGIN
gcc -o semtest semtest.c || { echo SEMAPHORE_FAILED; exit 1; }
gcc -DHITOS_GUEST -o pc pc.c || { echo SEMAPHORE_FAILED; exit 1; }
gcc -DHITOS_GUEST -DPC_UNSYNC -o pc-nosync pc.c || { echo SEMAPHORE_FAILED; exit 1; }
./semtest || { echo SEMAPHORE_FAILED; exit 1; }
echo PC_BEGIN
./pc || { echo SEMAPHORE_FAILED; exit 1; }
echo PC_END
echo PC_UNSYNC_BEGIN
# Read the C program's status marker and observed bounds errors in the audit.
./pc-nosync || :
echo PC_UNSYNC_END
sync
echo SEMAPHORE_END
