set -e
PATH=/bin:/usr/bin:/usr/local/bin
export PATH
cd /usr/root
gcc -DHITOS_GUEST -o producer producer.c || { echo SHM_FAILED; exit 1; }
gcc -DHITOS_GUEST -o consumer consumer.c || { echo SHM_FAILED; exit 1; }
gcc -DHITOS_GUEST -o shmtest shmtest.c || { echo SHM_FAILED; exit 1; }
gcc -o maptest maptest.c || { echo SHM_FAILED; exit 1; }
./maptest
./maptest
echo SHM_PC_BEGIN
./consumer 7321 &
# The producer returns only after the consumer posts DONE.
# The original guest shell can hang in wait after it has reaped the child.
./producer 7321 || { echo SHM_FAILED; exit 1; }
echo SHM_PC_END
./shmtest || { echo SHM_FAILED; exit 1; }
sync
echo SHM_END
