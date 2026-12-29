#!/usr/bin/env php
<?php
// Entry point of @@{app.name|comment}. Start it with ./run.sh or: php app.php
declare(strict_types=1);

error_reporting(E_ALL);
set_error_handler(fn(int $no, string $msg) => throw new RuntimeException($msg));  // warnings become readable errors
require __DIR__ . '/src/config.php';
require __DIR__ . '/src/core.php';
require __DIR__ . '/src/@@{kind}.php';
exit(main(array_slice($argv, 1)));
