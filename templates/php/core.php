<?php
// What @@{app.name|comment} can do.
//
// Every ability is a plain function that takes text and returns text. COMMANDS describes
// them, so the interface can list, document and call them. To add your own: write a
// function, then add an entry to COMMANDS.
declare(strict_types=1);

const LIMIT = 2000;  // most lines any search returns
@@if need.walk

/** Every regular file below a folder, skipping hidden folders and links. */
function files_in(string $folder): Generator
{
    $root = home_path($folder ?: '.');
    if (!is_dir($root)) {
        throw new RuntimeException("Folder not found: $root");
    }
    $names = array_diff(scandir($root), ['.', '..']);
    foreach ($names as $name) {
        $path = rtrim($root, '/') . '/' . $name;
        if (is_file($path) && !is_link($path)) {
            yield $path;
        }
    }
    foreach ($names as $name) {
        $path = rtrim($root, '/') . '/' . $name;
        if (is_dir($path) && !is_link($path) && $name[0] !== '.') {
            yield from files_in($path);
        }
    }
}
@@end
@@if need.walk || use.hash_file

function home_path(string $path): string
{
    return preg_replace_callback('#^~(?=$|/)#', fn() => (string) getenv('HOME'), $path);
}
@@end
@@if use.find_files || use.disk_usage

function size_text(float $n): string
{
    if ($n < 1024) {
        return "$n B";
    }
    foreach (['KB', 'MB', 'GB', 'TB'] as $unit) {
        $n /= 1024;
        if ($n < 1024) {
            break;
        }
    }
    return sprintf('%.1f %s', $n, $unit);
}
@@end
@@if use.search_text || use.replace_in_files

/** File content, or null for binary files and anything unreadable. */
function read_text(string $path): ?string
{
    $text = is_readable($path) ? file_get_contents($path) : false;
    return $text === false || str_contains(substr($text, 0, 4096), "\0") ? null : $text;
}
@@end
@@if need.csv

/** Header and rows. The separator (comma, semicolon or tab) is detected. */
function table_of(string $text): array
{
    $first = strtok($text, "\n") ?: '';
    $sep = ',';
    foreach ([';', "\t"] as $c) {
        if (substr_count($first, $c) > substr_count($first, $sep)) {
            $sep = $c;
        }
    }
    $f = fopen('php://memory', 'r+');
    fwrite($f, $text);
    rewind($f);
    $rows = [];
    while (($row = fgetcsv($f, null, $sep, '"', '')) !== false) {
        if ($row !== [null]) {
            $rows[] = $row;
        }
    }
    if (!$rows) {
        throw new RuntimeException('Paste a table with a header row first.');
    }
    $head = array_shift($rows);
    return [$head, array_map(fn($r) => array_pad($r, count($head), ''), $rows)];
}
@@end
@@if use.json_to_csv || use.csv_filter || use.csv_sort

function write_csv(array $rows): string
{
    $cell = fn(string $c) => preg_match('/[",\r\n]/', $c) ? '"' . str_replace('"', '""', $c) . '"' : $c;
    return implode('', array_map(fn($r) => implode(',', array_map($cell, $r)) . "\n", $rows));
}
@@end
@@if use.csv_filter || use.csv_sort

function column_of(array $head, string $name): int
{
    foreach ($head as $i => $h) {
        if (mb_strtolower(trim($h)) === mb_strtolower(trim($name))) {
            return $i;
        }
    }
    throw new RuntimeException("No column named '$name'. Columns: " . implode(', ', $head));
}
@@end
@@if use.json_format || use.json_to_yaml || use.json_to_csv

/** Objects stay objects, so {} and [] are not mixed up. */
function read_json(string $text): mixed
{
    try {
        return json_decode($text, false, 200, JSON_THROW_ON_ERROR);
    } catch (JsonException $e) {
        throw new RuntimeException('This is not valid JSON: ' . $e->getMessage());
    }
}
@@end
@@if use.json_format || use.csv_to_json

function pretty_json(mixed $data): string
{
    $text = json_encode($data, JSON_PRETTY_PRINT | JSON_UNESCAPED_UNICODE | JSON_UNESCAPED_SLASHES | JSON_THROW_ON_ERROR);
    return preg_replace_callback('/^( {4})+/m', fn($m) => str_repeat(' ', strlen($m[0]) >> 1), $text);
}
@@end
@@if use.http_request

function http_request(string $method, string $url, string $headers, string $body): string
{
    if (!str_contains($url, '://')) {
        $url = 'https://' . $url;
    }
    if (!preg_match('#^https?://#i', $url)) {
        throw new RuntimeException('Only http and https addresses are supported.');
    }
    $list = array_values(array_filter(array_map('trim', explode("\n", $headers)), fn($h) => str_contains($h, ':')));
    $list[] = 'User-Agent: @@{app.slug}/@@{app.version|sq}';
    if ($body !== '') {
        $list[] = 'Content-Length: ' . strlen($body);
        if (!preg_grep('/^content-type:/i', $list)) {
            $list[] = 'Content-Type: ' . (in_array($body[0], ['{', '['], true) ? 'application/json' : 'text/plain');
        }
    }
    $context = stream_context_create(['http' => ['method' => strtoupper($method) ?: 'GET', 'header' => $list, 'content' => $body, 'ignore_errors' => true, 'timeout' => 30, 'follow_location' => 1]]);
    try {
        $stream = fopen($url, 'r', false, $context);
    } catch (RuntimeException $e) {
        throw new RuntimeException('Request failed: ' . preg_replace('/^fopen\(.*?\): /', '', $e->getMessage()));
    }
    $meta = stream_get_meta_data($stream)['wrapper_data'];
    $start = max(array_keys(array_filter($meta, fn($l) => str_starts_with($l, 'HTTP/'))));  // after redirects
    $status = preg_replace('#^HTTP/\S+#', 'HTTP', $meta[$start]);
    return $status . "\n" . implode("\n", array_slice($meta, $start + 1)) . "\n\n" . stream_get_contents($stream, 5_000_000);
}
@@end
@@if use.port_scan

function port_scan(string $host, string $ports): string
{
    $wanted = [];
    foreach (array_filter(explode(',', str_replace(' ', '', $ports))) as $part) {
        [$low, $high] = explode('-', $part) + [1 => ''];
        if (!ctype_digit($low)) {
            throw new RuntimeException("Not a port: $part");
        }
        for ($p = (int) $low; $p <= (int) ($high ?: $low) && count($wanted) < LIMIT; $p++) {
            if ($p > 0 && $p < 65536) {
                $wanted[] = $p;
            }
        }
    }
    $address = gethostbyname($host);
    $open = [];
    foreach (array_chunk($wanted, 64) as $batch) {  // 64 connections at a time, without blocking
        $sockets = [];
        foreach ($batch as $p) {
            $s = @stream_socket_client("tcp://$address:$p", $code, $msg, 0.6, STREAM_CLIENT_CONNECT | STREAM_CLIENT_ASYNC_CONNECT);
            if ($s) {
                $sockets[$p] = $s;
            }
        }
        $until = microtime(true) + 0.6;
        while ($sockets && microtime(true) < $until) {
            $r = $e = null;
            $w = $sockets;
            if (!stream_select($r, $w, $e, 0, 100_000)) {
                continue;
            }
            foreach ($w as $s) {
                $p = array_search($s, $sockets, true);
                if (stream_socket_get_name($s, true) !== false) {
                    $open[] = $p;
                }
                fclose($s);
                unset($sockets[$p]);
            }
        }
    }
    sort($open);
    $lines = array_map(fn($p) => "$p\topen", $open);
    $lines[] = count($open) . ' of ' . count($wanted) . " ports open on $host ($address)";
    return implode("\n", $lines);
}
@@end
@@if use.dns_lookup

function dns_lookup(string $host): string
{
    $found = gethostbynamel(trim($host)) ?: [];
    foreach (@dns_get_record(trim($host), DNS_AAAA) ?: [] as $r) {
        $found[] = $r['ipv6'];
    }
    if (!$found) {
        throw new RuntimeException("No address found for $host");
    }
    sort($found);
    return implode("\n", array_unique($found));
}
@@end
@@if use.find_files

function find_files(string $dir, string $pattern): string
{
    $hits = [];
    foreach (files_in($dir) as $path) {
        if ($pattern !== '' && mb_stripos(basename($path), $pattern) === false) {
            continue;
        }
        $hits[] = "$path\t" . size_text(filesize($path));
        if (count($hits) >= LIMIT) {
            break;
        }
    }
    return implode("\n", [...$hits, count($hits) . ' files']);
}
@@end
@@if use.search_text

function search_text(string $dir, string $query): string
{
    if ($query === '') {
        throw new RuntimeException('Enter the text to search for.');
    }
    $hits = [];
    foreach (files_in($dir) as $path) {
        $text = read_text($path);
        if ($text === null || !str_contains($text, $query)) {
            continue;
        }
        foreach (explode("\n", $text) as $i => $line) {
            if (str_contains($line, $query) && count($hits) < LIMIT) {
                $hits[] = "$path:" . ($i + 1) . ': ' . mb_substr(trim($line), 0, 200);
            }
        }
    }
    return implode("\n", [...$hits, count($hits) . ' matches']);
}
@@end
@@if use.bulk_rename

function bulk_rename(string $dir, string $find, string $replace, string $apply): string
{
    if ($find === '' || str_contains($replace, '/')) {
        throw new RuntimeException('Enter the text to find. The new text cannot contain a slash.');
    }
    [$lines, $count] = [[], 0];
    foreach (iterator_to_array(files_in($dir), false) as $path) {
        if (!str_contains(basename($path), $find)) {
            continue;
        }
        $name = str_replace($find, $replace, basename($path));
        $target = dirname($path) . '/' . $name;
        if (file_exists($target)) {
            $lines[] = "skipped, already exists: $target";
            continue;
        }
        $lines[] = "$path -> $name";
        $count++;
        if ($apply === 'yes') {
            rename($path, $target);
        }
    }
    return implode("\n", [...$lines, "$count files " . ($apply === 'yes' ? 'renamed' : "would be renamed. Turn on 'Apply changes' to do it.")]);
}
@@end
@@if use.replace_in_files

function replace_in_files(string $dir, string $find, string $replace, string $apply): string
{
    if ($find === '') {
        throw new RuntimeException('Enter the text to find.');
    }
    [$lines, $total] = [[], 0];
    foreach (files_in($dir) as $path) {
        $text = read_text($path);
        $count = $text === null ? 0 : substr_count($text, $find);
        if (!$count) {
            continue;
        }
        $lines[] = "$path: $count";
        $total += $count;
        if ($apply === 'yes') {
            file_put_contents($path, str_replace($find, $replace, $text));
        }
    }
    return implode("\n", [...$lines, "$total matches " . ($apply === 'yes' ? 'replaced' : "would be replaced. Turn on 'Apply changes' to do it.")]);
}
@@end
@@if use.hash_file

function hash_file_sha256(string $path): string
{
    $file = home_path($path);
    if (!is_file($file)) {
        throw new RuntimeException("File not found: $path");
    }
    return hash_file('sha256', $file) . "  $path";
}
@@end
@@if use.disk_usage

function disk_usage(string $dir): string
{
    $root = rtrim(home_path($dir ?: '.'), '/');
    $sizes = [];
    foreach (files_in($dir) as $path) {
        $parts = explode('/', substr($path, strlen($root) + 1), 2);
        $name = $parts[0] . (count($parts) > 1 ? '/' : '');
        $sizes[$name] = ($sizes[$name] ?? 0) + filesize($path);
    }
    arsort($sizes);
    $lines = [];
    foreach ($sizes + ['total' => array_sum($sizes)] as $name => $n) {
        $lines[] = sprintf('%10s  %s', size_text($n), $name);
    }
    return implode("\n", $lines);
}
@@end
@@if use.json_format

function json_format(string $text): string
{
    return pretty_json(read_json($text));
}
@@end
@@if use.markdown_to_html

function markdown_to_html(string $text): string
{
    $esc = fn(string $s) => htmlspecialchars($s, ENT_QUOTES | ENT_SUBSTITUTE | ENT_HTML5);
    $inline = fn(string $s) => preg_replace(
        ['/`([^`]+)`/', '/\*\*([^*]+)\*\*/', '/\*([^*]+)\*/', '~\[([^\]]+)\]\(((?:https?:|/|#|mailto:)[^)\s]*)\)~'],
        ['<code>$1</code>', '<strong>$1</strong>', '<em>$1</em>', '<a href="$2">$1</a>'],
        $esc($s),
    );
    [$out, $para, $inList, $inCode] = [[], [], false, false];
    $flush = function () use (&$out, &$para, &$inList, $inline): void {
        if ($para) {
            $out[] = '<p>' . $inline(implode(' ', $para)) . '</p>';
        }
        if ($inList) {
            $out[] = '</ul>';
        }
        [$para, $inList] = [[], false];
    };
    foreach (preg_split('/\r?\n/', preg_replace('/\n$/', '', $text)) as $line) {
        if (str_starts_with($line, '```')) {
            $flush();
            $out[] = $inCode ? '</code></pre>' : '<pre><code>';
            $inCode = !$inCode;
        } elseif ($inCode) {
            $out[] = $esc($line);
        } elseif (preg_match('/^(#{1,6})\s+(.*)/', $line, $m)) {
            $flush();
            $level = strlen($m[1]);
            $out[] = "<h$level>" . $inline($m[2]) . "</h$level>";
        } elseif (preg_match('/^\s*[-*]\s+(.*)/', $line, $m)) {
            if (!$inList) {
                $flush();
                $out[] = '<ul>';
                $inList = true;
            }
            $out[] = '<li>' . $inline($m[1]) . '</li>';
        } elseif (trim($line) !== '') {
            $para[] = trim($line);
        } else {
            $flush();
        }
    }
    $flush();
    return implode("\n", $out);
}
@@end
@@if use.text_stats

function text_stats(string $text): string
{
    $words = count(preg_split('/\s+/u', $text, -1, PREG_SPLIT_NO_EMPTY));
    $lines = $text === '' ? 0 : substr_count(preg_replace('/\n$/', '', $text), "\n") + 1;
    return "Lines\t$lines\nWords\t$words\nCharacters\t" . mb_strlen($text) . "\nBytes\t" . strlen($text) . "\nReading time\t" . max(1, (int) round($words / 220)) . ' min';
}
@@end
@@if use.sort_lines

function sort_lines(string $text, string $unique): string
{
    $lines = explode("\n", preg_replace('/\n$/', '', $text));
    if ($unique === 'yes') {
        $lines = array_unique($lines);
    }
    sort($lines, SORT_STRING);
    return implode("\n", $lines);
}
@@end
@@if use.json_to_yaml

function json_to_yaml(string $text): string
{
    $scalar = function (mixed $v): string {
        if (is_string($v) && preg_match('#^[A-Za-z_][A-Za-z0-9_ ./@-]*$#D', $v) && trim($v) === $v && !preg_match('/^(true|false|null|yes|no|on|off)$/i', $v)) {
            return $v;
        }
        return json_encode($v, JSON_UNESCAPED_UNICODE | JSON_UNESCAPED_SLASHES);
    };
    $nested = fn(mixed $v) => (is_array($v) || is_object($v)) && (array) $v !== [];
    $write = function (mixed $v, string $pad) use (&$write, $scalar, $nested): array {
        $out = [];
        foreach ((array) $v as $key => $x) {
            $lead = is_array($v) ? '-' : $scalar((string) $key) . ':';
            if (!$nested($x)) {
                $out[] = "$pad$lead " . $scalar($x);
                continue;
            }
            $inner = $write($x, $pad . '  ');
            if (is_array($v)) {  // put the first member next to the dash
                $inner[0] = $pad . '- ' . ltrim($inner[0]);
            } else {
                $out[] = $pad . $lead;
            }
            array_push($out, ...$inner);
        }
        return $out;
    };
    $data = read_json($text);
    return $nested($data) ? implode("\n", $write($data, '')) : $scalar($data);
}
@@end
@@if use.csv_to_json

function csv_to_json(string $text): string
{
    [$head, $rows] = table_of($text);
    $value = fn(string $s) => is_numeric($s) && !preg_match('/^-?0\d/', $s) ? $s + 0 : $s;
    return pretty_json(array_map(fn($r) => array_combine($head, array_map($value, array_slice($r, 0, count($head)))), $rows));
}
@@end
@@if use.json_to_csv

function json_to_csv(string $text): string
{
    $data = read_json($text);
    if (!is_array($data) || array_filter($data, fn($x) => !is_object($x))) {
        throw new RuntimeException('Expected an array of objects, like [{"name": "Ada"}].');
    }
    $head = [];
    foreach ($data as $row) {
        $head += array_fill_keys(array_keys((array) $row), true);
    }
    $head = array_map('strval', array_keys($head));
    $cell = fn(mixed $v) => $v === null ? '' : (is_string($v) ? $v : json_encode($v, JSON_UNESCAPED_UNICODE | JSON_UNESCAPED_SLASHES));
    return write_csv([$head, ...array_map(fn($row) => array_map(fn($k) => $cell($row->$k ?? null), $head), $data)]);
}
@@end
@@if use.base64_encode

function base64_encode_text(string $text): string
{
    return base64_encode($text);
}
@@end
@@if use.base64_decode

function base64_decode_text(string $text): string
{
    $out = base64_decode($text, true);
    if ($out === false) {
        throw new RuntimeException('This is not valid Base64.');
    }
    return $out;
}
@@end
@@if use.url_encode

function url_encode(string $text): string
{
    return rawurlencode($text);
}
@@end
@@if use.hash_text

function hash_text(string $text): string
{
    return hash('sha256', $text);
}
@@end
@@if use.timestamp

function timestamp(string $value): string
{
    $value = trim($value);
    if (preg_match('/^-?\d+$/', $value)) {
        return gmdate('Y-m-d H:i:s', (int) $value) . ' UTC';
    }
    try {
        return (string) (new DateTimeImmutable(str_replace(' UTC', '', $value), new DateTimeZone('UTC')))->getTimestamp();
    } catch (Exception) {
        throw new RuntimeException('Use Unix seconds or YYYY-MM-DD HH:MM:SS.');
    }
}
@@end
@@if use.csv_stats

function csv_stats(string $text): string
{
    [$head, $rows] = table_of($text);
    $out = ["column\tfilled\tempty\tmin\tmax\tmean"];
    foreach ($head as $i => $name) {
        $cells = array_values(array_filter(array_column($rows, $i), fn($c) => $c !== ''));
        [$low, $high, $mean] = ['', '', '-'];
        if ($cells && count(array_filter($cells, 'is_numeric')) === count($cells)) {
            $n = array_map('floatval', $cells);
            [$low, $high, $mean] = [(string) min($n), (string) max($n), (string) (float) sprintf('%.4g', array_sum($n) / count($n))];
        } elseif ($cells) {
            sort($cells, SORT_STRING);
            [$low, $high] = [$cells[0], $cells[count($cells) - 1]];
        }
        $out[] = implode("\t", [$name, count($cells), count($rows) - count($cells), $low, $high, $mean]);
    }
    $out[] = count($rows) . ' rows';
    return implode("\n", $out);
}
@@end
@@if use.csv_filter

function csv_filter(string $text, string $column, string $contains): string
{
    [$head, $rows] = table_of($text);
    $i = column_of($head, $column);
    return write_csv([$head, ...array_filter($rows, fn($r) => $contains === '' || mb_stripos($r[$i], $contains) !== false)]);
}
@@end
@@if use.csv_sort

function csv_sort(string $text, string $column, string $order): string
{
    [$head, $rows] = table_of($text);
    $i = column_of($head, $column);
    // Numbers first, in numeric order, then text.
    $compare = fn(string $a, string $b) => is_numeric($a) && is_numeric($b) ? $a + 0 <=> $b + 0 : (is_numeric($a) ? -1 : (is_numeric($b) ? 1 : strcmp(mb_strtolower($a), mb_strtolower($b))));
    usort($rows, fn($a, $b) => $compare($a[$i], $b[$i]) * ($order === 'desc' ? -1 : 1));
    return write_csv([$head, ...$rows]);
}
@@end
@@if use.system_info

function system_info(): string
{
    $cpus = is_readable('/proc/cpuinfo') ? substr_count((string) file_get_contents('/proc/cpuinfo'), "processor\t") : (int) (getenv('NUMBER_OF_PROCESSORS') ?: shell_exec('sysctl -n hw.ncpu 2>/dev/null'));
    return "System\t" . php_uname('s') . ' ' . php_uname('r') . "\nMachine\t" . php_uname('m') . "\nProcessors\t$cpus\nHost\t" . php_uname('n') . "\nRuntime\tPHP " . PHP_VERSION . "\nFolder\t" . getcwd();
}
@@end
@@if need.notes

function notes_file(): string
{
    return (getenv('HOME') ?: getenv('USERPROFILE')) . '/.@@{app.slug}-notes.txt';
}

/** @return list<string> */
function notes(): array
{
    return is_file(notes_file()) ? file(notes_file(), FILE_IGNORE_NEW_LINES | FILE_SKIP_EMPTY_LINES) : [];
}
@@end
@@if use.note_add

function note_add(string $text): string
{
    if (trim($text) === '') {
        throw new RuntimeException('The note is empty.');
    }
    file_put_contents(notes_file(), preg_replace('/\s+/', ' ', trim($text)) . "\n", FILE_APPEND | LOCK_EX);
    return 'Saved as note ' . count(notes()) . '.';
}
@@end
@@if use.note_list

function note_list(): string
{
    $lines = [];
    foreach (notes() as $i => $n) {
        $lines[] = ($i + 1) . "\t$n";
    }
    return implode("\n", $lines) ?: 'No notes yet.';
}
@@end
@@if use.note_remove

function note_remove(string $number): string
{
    $notes = notes();
    $i = (int) $number;
    if ($i < 1 || $i > count($notes)) {
        throw new RuntimeException("There is no note $number.");
    }
    [$gone] = array_splice($notes, $i - 1, 1);
    file_put_contents(notes_file(), implode('', array_map(fn($n) => "$n\n", $notes)), LOCK_EX);
    return "Removed: $gone";
}
@@end
@@for c in cmds
@@if c.custom

/** @@{c.help|comment} */
function @@{c.id}(string ...$args): string
{
    // Your code goes here. As a start it fills the text below with the values entered.
    $out = '@@{c.template|sq}';
@@for p in c.params
    $out = str_replace('{@@{p.name}}', $args['@@{p.name}'], $out);
@@end
    return $out;
}
@@end
@@end

const COMMANDS = [
@@for c in cmds
    ['id' => '@@{c.id}', 'name' => '@@{c.name}', 'run' => '@@{c.id}@@{?c.id == 'hash_file':_sha256}@@{?c.id == 'base64_encode':_text}@@{?c.id == 'base64_decode':_text}', 'title' => '@@{c.title|sq}', 'help' => '@@{c.help|sq}', 'params' => [
@@for p in c.params
        ['name' => '@@{p.name}', 'label' => '@@{p.label|sq}', 'type' => '@@{p.type}', 'default' => '@@{p.default|sq}', 'choices' => ['@@{p.choice_list|sq}']],
@@end
    ]],
@@end
];

/** Runs a command by id or name. Missing values fall back to their defaults. */
function run(string $command, array $args): string
{
    foreach (COMMANDS as $c) {
        if ($c['id'] === $command || $c['name'] === $command) {
            $values = [];
            foreach ($c['params'] as $p) {
                $values[$p['name']] = (string) ($args[$p['name']] ?? $p['default']);
            }
            return $c['run'](...$values);
        }
    }
    throw new RuntimeException("Unknown command: $command");
}
