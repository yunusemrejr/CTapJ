<?php
// Starts PHP's built-in server for development and for local use. On a real web host,
// point the document root at public/ instead; public/.htaccess takes care of the rest.
declare(strict_types=1);
require __DIR__ . '/config.php';

$host = config('host', '127.0.0.1');
$port = (int) config('port', '@@{port}');
$probe = @stream_socket_server("tcp://$host:$port", $code, $message);
if (!$probe) {
    fwrite(STDERR, "Cannot use port $port: $message. Change it in @@{cfg.file}.\n");
    exit(1);
}
fclose($probe);
$url = 'http://' . ($host === '0.0.0.0' ? '127.0.0.1' : $host) . ":$port";
echo APP_NAME . " is running at $url  (stop with Ctrl+C)\n";
putenv('PHP_CLI_SERVER_WORKERS=4');
$command = [PHP_BINARY, '-d', 'display_errors=0', '-S', "$host:$port", '-t', ROOT . '/public', ROOT . '/public/index.php'];
$server = proc_open($command, [STDIN, STDOUT, config('log') === 'true' ? STDERR : ['file', PHP_OS_FAMILY === 'Windows' ? 'NUL' : '/dev/null', 'w']], $pipes);
if (!$server) {
    exit(1);
}
if (function_exists('pcntl_signal')) {  // stop the server together with this script
    pcntl_async_signals(true);
    foreach ([SIGINT, SIGTERM] as $signal) {
        pcntl_signal($signal, function () use ($server): void {
            proc_terminate($server);
            exit(0);
        });
    }
}
@@if local
if (config('open_window', 'true') === 'true') {
    usleep(400_000);
    $open = match (PHP_OS_FAMILY) {
        'Darwin' => 'open ' . escapeshellarg($url),
        'Windows' => 'start "" ' . escapeshellarg($url),
        default => 'xdg-open ' . escapeshellarg($url) . ' >/dev/null 2>&1 &',
    };
    exec($open);
}
@@end
while (proc_get_status($server)['running']) {
    usleep(300_000);
}
exit(0);
