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
child=$!
./producer 7321
wait "$child"
echo SHM_PC_END
./shmtest
sync
echo SHM_END
