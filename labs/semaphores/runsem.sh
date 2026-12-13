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
if ./pc-nosync; then
    echo PC_UNSYNC_UNEXPECTED_SUCCESS
    echo SEMAPHORE_FAILED
    exit 1
fi
echo PC_UNSYNC_EXPECTED_FAILURE
sync
echo SEMAPHORE_END
