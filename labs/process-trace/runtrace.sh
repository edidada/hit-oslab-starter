set -e
PATH=/bin:/usr/bin:/usr/local/bin
export PATH
cd /usr/root
echo PROCESS_TRACE_BEGIN
gcc -o process process.c
./process
sync
echo TRACE_FILE_BEGIN
cat /var/process.log
echo TRACE_FILE_END
echo PROCESS_TRACE_END
