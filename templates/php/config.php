<?php
// Settings from @@{cfg.file}, overridable with environment variables (port -> APP_PORT).
// The reader understands flat JSON, YAML, TOML, INI and .env files, so the format can
// change without new packages.
declare(strict_types=1);

const APP_NAME = '@@{app.name|sq}';
const APP_TAGLINE = '@@{app.tagline|sq}';
const APP_VERSION = '@@{app.version|sq}';
const APP_AUTHOR = '@@{app.author|sq}';

define('ROOT', dirname(__DIR__));
define('DATA', getenv('APP_DATA_DIR') ?: ROOT . '/data');

/** @return array<string, string> */
function parse_config(string $text): array
{
    $values = [];
    foreach (preg_split('/\r?\n/', $text) as $line) {
        $line = rtrim(trim($line), ',');
        if (preg_match('/^["\']?([\w.-]+)["\']?\s*[:=]\s*(.*)$/', $line, $m) && !str_starts_with($line, '//')) {
            $values[strtolower($m[1])] = trim($m[2], "\"'");
        }
    }
    return $values;
}

function config(string $key, string $default = ''): string
{
    static $values = null;
    $values ??= is_file(ROOT . '/@@{cfg.file}') ? parse_config((string) file_get_contents(ROOT . '/@@{cfg.file}')) : [];
    $env = getenv('APP_' . strtoupper($key));
    return $env !== false ? $env : ($values[$key] ?? $default);
}
