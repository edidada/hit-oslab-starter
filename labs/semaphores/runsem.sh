set -e
PATH=/bin:/usr/bin:/usr/local/bin
export PATH
cd /usr/root
echo SEMAPHORE_BEGIN
gcc -o semtest semtest.c
gcc -DHITOS_GUEST -o pc pc.c
gcc -DHITOS_GUEST -DPC_UNSYNC -o pc-nosync pc.c
./semtest
echo PC_BEGIN
./pc
echo PC_END
echo PC_UNSYNC_BEGIN
if ./pc-nosync; then
    echo PC_UNSYNC_UNEXPECTED_SUCCESS
    exit 1
fi
echo PC_UNSYNC_EXPECTED_FAILURE
sync
echo SEMAPHORE_END
