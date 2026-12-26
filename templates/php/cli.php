<?php
// Command line interface: <command> [values in order] [--name value].
declare(strict_types=1);

const PROG = '@@{app.slug}';

function paint(string $text, string $code): string
{
    static $on = null;
    $on ??= stream_isatty(STDOUT) && config('color', 'auto') !== 'off';
    return $on ? "\033[{$code}m$text\033[0m" : $text;
}

function usage(): string
{
    $width = max(0, ...array_map(fn($c) => strlen($c['name']), COMMANDS)) + 2;
    $lines = [paint(APP_NAME, '1;38;2;@@{brand.primary_rgb}') . ' ' . APP_VERSION, APP_TAGLINE, '', 'Usage: ' . PROG . ' <command> [values] [--option value]', '', 'Commands:'];
    foreach (COMMANDS as $c) {
        $lines[] = '  ' . paint(str_pad($c['name'], $width), '1') . $c['help'];
    }
    return implode("\n", [...$lines, '', "Run '" . PROG . " <command> --help' for the options of a command.", 'Long text can come from a file (@name.txt) or from standard input (-).']);
}

function command_help(array $c): string
{
    $lines = [paint($c['name'], '1') . ': ' . $c['help']];
    if ($c['params']) {
        array_push($lines, '', 'Options:');
    }
    foreach ($c['params'] as $p) {
        $extra = match ($p['type']) { 'choice' => ' one of ' . str_replace(',', ', ', $p['choices'][0]), 'yesno' => ' (yes or no)', default => '' };
        $lines[] = sprintf('  --%-12s %s%s%s', $p['name'], $p['label'], $extra, $p['default'] !== '' ? " [default: {$p['default']}]" : '');
    }
    return implode("\n", $lines);
}

function fail(int $code, string $message): int
{
    fwrite(STDERR, $message . "\n");
    return $code;
}

function main(array $argv): int
{
    $first = $argv[0] ?? '--help';
    if (in_array($first, ['-h', '--help', 'help'], true)) {
        echo usage(), "\n";
        return 0;
    }
    if (in_array($first, ['-v', '--version'], true)) {
        echo APP_NAME, ' ', APP_VERSION, "\n", APP_AUTHOR, "\n";
        return 0;
    }
    $found = array_values(array_filter(COMMANDS, fn($c) => $c['name'] === $first || $c['id'] === $first));
    if (!$found) {
        return fail(2, "Unknown command: $first. Run '" . PROG . " --help' to see all commands.");
    }
    $c = $found[0];
    $types = array_column($c['params'], 'type', 'name');
    $args = [];
    $rest = array_slice($argv, 1);
    while ($rest) {
        $word = array_shift($rest);
        if ($word === '-h' || $word === '--help') {
            echo command_help($c), "\n";
            return 0;
        }
        if (str_starts_with($word, '--') && strlen($word) > 2) {
            [$name, $value] = explode('=', substr($word, 2), 2) + [1 => null];
            $name = str_replace('-', '_', $name);
            if (!isset($types[$name])) {
                return fail(2, "Unknown option: --$name");
            }
            $value ??= $types[$name] === 'yesno' && !in_array($rest[0] ?? '', ['yes', 'no'], true) ? 'yes' : (array_shift($rest) ?? '');
        } else {
            $name = array_values(array_diff(array_keys($types), array_keys($args)))[0] ?? null;
            if ($name === null) {
                return fail(2, "Too many values: $word");
            }
            $value = $word;
        }
        if ($types[$name] === 'long' && $value === '-') {
            $value = (string) stream_get_contents(STDIN);
        } elseif ($types[$name] === 'long' && str_starts_with($value, '@')) {
            if (!is_readable(substr($value, 1))) {
                return fail(1, 'Cannot read ' . substr($value, 1));
            }
            $value = (string) file_get_contents(substr($value, 1));
        }
        $args[$name] = $value;
    }
    // Piped input feeds the first parameter when it is a long one and was not given.
    $p = $c['params'][0] ?? null;
    if ($p && $p['type'] === 'long' && !isset($args[$p['name']]) && !stream_isatty(STDIN)) {
        $args[$p['name']] = (string) stream_get_contents(STDIN);
    }
    try {
        $out = run($c['id'], $args);
        echo $out, str_ends_with($out, "\n") ? '' : "\n";
        return 0;
    } catch (Throwable $e) {
        return fail(1, paint('Error: ', '1;31') . $e->getMessage());
    }
}
