<?php
// Full-screen terminal interface. Uses ANSI escape codes and the system's stty command.
declare(strict_types=1);

const BAR = "\033[48;2;@@{brand.primary_rgb}m\033[38;2;@@{brand.on_primary_rgb}m", PICK = "\033[1;38;2;@@{brand.accent_rgb}m";
const DIM = "\033[2m", BOLD = "\033[1m", OFF = "\033[0m", MENU = 28;

final class App
{
    private int $pick = 0, $top = 0, $cols = 80, $rows = 24;
    /** @var list<string> */
    private array $out = [];
    private bool $onOutput = false;
    private string $prompt = '';

    private function key(): string
    {
        $c = fread(STDIN, 1);
        if ($c === false || $c === '') {
            return 'quit';
        }
        if ($c === "\033") {
            $r = [STDIN];
            $w = $e = null;
            if (!stream_select($r, $w, $e, 0, 50_000)) {
                return 'esc';
            }
            stream_set_blocking(STDIN, false);
            $seq = (string) fread(STDIN, 8);
            stream_set_blocking(STDIN, true);
            return ['[A' => 'up', '[B' => 'down', 'OA' => 'up', 'OB' => 'down', '[5~' => 'pgup', '[6~' => 'pgdn'][$seq] ?? '';
        }
        for ($n = ord($c) >= 0xF0 ? 3 : (ord($c) >= 0xE0 ? 2 : (ord($c) >= 0xC0 ? 1 : 0)); $n > 0; $n--) {
            $c .= fread(STDIN, 1);
        }
        return ["\r" => 'enter', "\n" => 'enter', "\t" => 'tab', "\x7f" => 'back', "\x03" => 'quit', "\x04" => 'quit'][$c] ?? $c;
    }

    private function draw(): void
    {
        [$this->rows, $this->cols] = array_map('intval', explode(' ', trim((string) shell_exec('stty size </dev/tty')) ?: '24 80'));
        $body = $this->rows - 3;
        $right = max(10, $this->cols - MENU - 3);
        $c = COMMANDS[$this->pick];
        $detail = [BOLD . $c['title'] . OFF, DIM . mb_substr($c['help'], 0, $right) . OFF, ''];
        foreach ($this->out ? array_slice($this->out, $this->top) : ['Press Enter to start.'] as $line) {
            $detail[] = mb_substr($line, 0, $right);
        }
        $first = max(0, $this->pick - $body + 1);
        $screen = "\033[H" . BAR . mb_str_pad(mb_substr(' ' . APP_NAME . '  ' . APP_TAGLINE, 0, $this->cols), $this->cols) . OFF;
        for ($y = 0; $y < $body; $y++) {
            $i = $first + $y;
            $on = $i === $this->pick;
            $left = isset(COMMANDS[$i]) ? ($on ? '> ' : '  ') . COMMANDS[$i]['title'] : '';
            $screen .= "\r\n" . ($on ? PICK : '') . mb_str_pad(mb_substr($left, 0, MENU), MENU) . OFF . DIM . ' | ' . OFF . ($detail[$y] ?? '') . "\033[K";
        }
        $keys = $this->onOutput ? 'Up/Down scroll   Esc back to the menu   q quit' : 'Up/Down choose   Enter run   Tab result   q quit';
        echo $screen, "\r\n", DIM, str_repeat('-', $this->cols), OFF, "\r\n", $this->prompt ?: DIM . $keys . OFF, "\033[K";
    }

    private function ask(string $label, string $text): ?string
    {
        while (true) {
            $this->prompt = PICK . "$label:" . OFF . ' ' . mb_substr($text, -max(8, $this->cols - mb_strlen($label) - 4)) . "\033[7m \033[0m";
            $this->draw();
            $key = $this->key();
            if ($key === 'enter') {
                return $text;
            }
            if ($key === 'esc' || $key === 'quit') {
                return null;
            }
            if ($key === 'back') {
                $text = mb_substr($text, 0, -1);
            } elseif (mb_strlen($key) === 1) {
                $text .= $key;
            }
        }
    }

    private function start(): void
    {
        $c = COMMANDS[$this->pick];
        $args = [];
        foreach ($c['params'] as $p) {
            $hint = match ($p['type']) { 'choice' => ' (' . str_replace(',', '/', $p['choices'][0]) . ')', 'yesno' => ' (yes/no)', 'long' => ' (or @file)', default => '' };
            $value = $this->ask($p['label'] . $hint, $p['default']);
            $this->prompt = '';
            if ($value === null) {
                return;
            }
            if ($p['type'] === 'long' && str_starts_with($value, '@')) {
                if (!is_readable(substr($value, 1))) {
                    $this->out = ['Cannot read ' . substr($value, 1)];
                    return;
                }
                $value = (string) file_get_contents(substr($value, 1));
            } elseif ($p['type'] === 'long') {
                $value = str_replace('\n', "\n", $value);
            }
            $args[$p['name']] = $value;
        }
        $this->prompt = 'Working...';
        $this->draw();
        try {
            $this->out = explode("\n", str_replace(["\t", "\r"], ['    ', ''], rtrim(run($c['id'], $args), "\n")));
        } catch (Throwable $e) {
            $this->out = ['Error: ' . $e->getMessage()];
        }
        [$this->prompt, $this->top, $this->onOutput] = ['', 0, true];
    }

    public function loop(): void
    {
        while (true) {
            $this->draw();
            $key = $this->key();
            $page = $this->rows - 6;
            if ($key === 'quit' || $key === 'q') {
                return;
            }
            if ($key === 'esc') {
                $this->onOutput = false;
            } elseif ($key === 'tab') {
                $this->onOutput = !$this->onOutput && $this->out;
            } elseif ($key === 'enter') {
                $this->start();
            }
            $step = ['up' => -1, 'k' => -1, 'down' => 1, 'j' => 1, 'pgup' => -$page, 'pgdn' => $page][$key] ?? 0;
            if ($this->onOutput) {
                $this->top = max(0, min($this->top + $step, count($this->out) - $page));
            } elseif ($step) {
                $this->pick = max(0, min($this->pick + $step, count(COMMANDS) - 1));
                [$this->out, $this->top] = [[], 0];
            }
        }
    }
}

function mb_str_pad_fallback(string $s, int $n): string
{
    return $s . str_repeat(' ', max(0, $n - mb_strlen($s)));
}
if (!function_exists('mb_str_pad')) {  // PHP 8.2
    function mb_str_pad(string $s, int $n): string
    {
        return mb_str_pad_fallback($s, $n);
    }
}

function main(array $argv): int
{
    $saved = PHP_OS_FAMILY === 'Windows' ? null : trim((string) shell_exec('stty -g </dev/tty 2>/dev/null'));
    if (!$saved || !stream_isatty(STDIN) || !stream_isatty(STDOUT)) {
        return plain();
    }
    shell_exec('stty raw -echo </dev/tty');
    echo "\033[?1049h\033[?25l\033[2J";
    try {
        (new App())->loop();
    } finally {
        shell_exec('stty ' . escapeshellarg($saved) . ' </dev/tty');
        echo "\033[?25h\033[?1049l";
    }
    return 0;
}

/** A numbered menu for terminals that cannot be switched to raw mode, like the Windows console. */
function plain(): int
{
    while (true) {
        echo "\n", APP_NAME, "\n";
        foreach (COMMANDS as $i => $c) {
            printf("%3d  %s\n", $i + 1, $c['title']);
        }
        echo 'Number, or q to quit: ';
        $line = fgets(STDIN);
        if ($line === false || trim($line) === 'q') {
            return 0;
        }
        $c = COMMANDS[(int) $line - 1] ?? null;
        if (!$c) {
            continue;
        }
        $args = [];
        foreach ($c['params'] as $p) {
            echo $p['label'], $p['default'] !== '' ? " [{$p['default']}]" : '', ': ';
            $value = rtrim((string) fgets(STDIN), "\r\n");
            $args[$p['name']] = $value === '' ? $p['default'] : str_replace('\n', "\n", $value);
        }
        try {
            echo run($c['id'], $args), "\n";
        } catch (Throwable $e) {
            echo 'Error: ', $e->getMessage(), "\n";
        }
    }
}
