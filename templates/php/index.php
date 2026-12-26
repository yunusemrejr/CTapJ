<?php
// HTTP entry point: static files from this folder and a JSON API under /api/.
//
// GET    /api/health                      is the server up?
@@if auth
// GET    /api/me                          the signed-in user
// POST   /api/signup, /api/login, /api/logout
@@end
@@if data
// GET    /api/c/<collection>              list: ?q= &page= &size= &parent=
// POST   /api/c/<collection>              create
// GET    /api/c/<collection>/<id>         read   (PUT changes, DELETE deletes)
@@end
@@if tools
// POST   /api/tools/<ability>             run a function from src/core.php
@@end
declare(strict_types=1);

require dirname(__DIR__) . '/src/config.php';
@@if tools
require dirname(__DIR__) . '/src/core.php';
@@end
@@if data
require dirname(__DIR__) . '/src/store.php';
@@end

/** An error the visitor should see; the code is the HTTP status. */
final class Problem extends Exception
{
}
@@if data

function store(): Store
{
    static $store = null;
    return $store ??= new Store();
}
@@end
@@if auth

// ---- accounts ------------------------------------------------------------------------------
const WEEK = 7 * 24 * 3600;

/** Signs session cookies. Created on first start and kept in data/secret.key. */
function secret(): string
{
    $file = DATA . '/secret.key';
    if (!is_file($file)) {
        is_dir(DATA) || mkdir(DATA, 0755, true);
        file_put_contents($file, bin2hex(random_bytes(32)));
        chmod($file, 0600);
    }
    return trim((string) file_get_contents($file));
}

function make_token(string $id): string
{
    $body = $id . '.' . (time() + WEEK);
    return $body . '.' . hash_hmac('sha256', $body, secret());
}

function read_token(string $token): ?array
{
    $parts = explode('.', $token);
    if (count($parts) !== 3 || !hash_equals(hash_hmac('sha256', "$parts[0].$parts[1]", secret()), $parts[2]) || (int) $parts[1] < time()) {
        return null;
    }
    return store()->find('users', ['id' => $parts[0]])['items'][0] ?? null;
}

function public_user(?array $u): ?array
{
    return $u ? array_intersect_key($u, ['id' => 1, 'name' => 1, 'email' => 1, 'role' => 1]) : null;
}

function send_cookie(string $value, int $age): void
{
    header("Set-Cookie: sid=$value; Max-Age=$age; Path=/; HttpOnly; SameSite=Lax" . (config('cookie_secure') === 'true' ? '; Secure' : ''));
}

/** Failed logins per address, kept in a small file because PHP starts fresh for every request. */
function throttle(bool $failed): void
{
    $file = DATA . '/logins.json';
    $key = hash('sha256', $_SERVER['REMOTE_ADDR'] ?? '');
    $all = is_file($file) ? (array) json_decode((string) file_get_contents($file), true) : [];
    $all = array_filter(array_map(fn($times) => array_values(array_filter($times, fn($t) => $t > time() - 900)), $all));
    if ($failed) {
        $all[$key][] = time();
        file_put_contents($file, json_encode($all), LOCK_EX);
    } elseif (count($all[$key] ?? []) >= 10) {
        throw new Problem('Too many attempts. Try again in a few minutes.', 429);
    }
}

function signup(array $v): array
{
    $name = mb_substr(trim((string) ($v['name'] ?? '')), 0, 80);
    $email = mb_substr(mb_strtolower(trim((string) ($v['email'] ?? ''))), 0, 200);
    $password = (string) ($v['password'] ?? '');
    if ($name === '' || !str_contains($email, '@')) {
        throw new Problem('Enter your name and a valid email address.', 400);
    }
    if (mb_strlen($password) < 8) {
        throw new Problem('Use a password with at least 8 characters.', 400);
    }
    if (store()->find('users', ['email' => $email])['total']) {
        throw new Problem('This email address is already registered.', 409);
    }
    $role = store()->find('users', [])['total'] ? 'user' : 'admin';  // the first account runs the site
    $user = ['id' => bin2hex(random_bytes(12)), 'name' => $name, 'email' => $email, 'password' => password_hash($password, PASSWORD_DEFAULT), 'role' => $role, 'created_at' => time()];
    store()->insert('users', $user);
    return $user;
}

function login(array $v): array
{
    throttle(false);
    $user = store()->find('users', ['email' => mb_strtolower(trim((string) ($v['email'] ?? '')))])['items'][0] ?? null;
    static $dummy = null;
    $dummy ??= $user ? '' : password_hash('x', PASSWORD_DEFAULT);  // unknown accounts take just as long to answer
    if (!password_verify((string) ($v['password'] ?? ''), $user['password'] ?? $dummy) || !$user) {
        throttle(true);
        throw new Problem('Email or password is not correct.', 401);
    }
    return $user;
}
@@end
@@if data

// ---- records -----------------------------------------------------------------------------------
function allowed(string $rule, ?array $user, ?array $record = null): bool
{
    if ($rule === 'public' || ($user['role'] ?? '') === 'admin') {
        return true;
    }
    if ($rule === 'owner') {
        return $user && (!$record || $record['user_id'] === $user['id']);
    }
    return $rule === 'user' && $user;
}

/** Returns a record the user may read; a child is only as visible as its parent. */
function fetch_record(string $name, string $id, ?array $user): array
{
    $record = store()->find($name, ['id' => $id])['items'][0] ?? null;
    if (!$record || !allowed(SCHEMA[$name]['read'], $user, $record)) {
        throw new Problem('This record does not exist or is private.', 404);
    }
    if (SCHEMA[$name]['parent'] && $record['parent_id']) {
        fetch_record(SCHEMA[$name]['parent'], $record['parent_id'], $user);
    }
    return $record;
}

/** Keeps known fields only, checks required ones and converts types. */
function clean(string $name, array $v): array
{
    $out = [];
    foreach (SCHEMA[$name]['fields'] as [$field, $type, $required]) {
        $value = $v[$field] ?? null;
        $label = str_replace('_', ' ', $field);
        if ($type === 'bool') {
            $out[$field] = in_array($value, [true, 1, 'true', 'yes', '1'], true);
            continue;
        }
        if ($value === null || is_array($value) || trim((string) $value) === '') {
            if ($required) {
                throw new Problem("Fill in: $label.", 400);
            }
            $out[$field] = $type === 'number' ? null : '';
        } elseif ($type === 'number') {
            is_numeric($value) || throw new Problem("This must be a number: $label.", 400);
            $out[$field] = (float) $value;
        } else {
            $out[$field] = mb_substr((string) $value, 0, $type === 'long' ? 100_000 : 500);
            if ($type === 'email' && !str_contains($out[$field], '@')) {
                throw new Problem('Enter a valid email address.', 400);
            }
        }
    }
    return $out;
}

function records(string $method, string $name, string $id, array $query, array $v, ?array $user): array
{
    $spec = SCHEMA[$name] ?? throw new Problem('Unknown collection.', 404);
    if ($id === '' && $method === 'GET') {
        $where = [];
        $parent = (string) ($query['parent'] ?? '');
        allowed($spec['read'], $user) || throw new Problem('Log in with an account that may see this.', $user ? 403 : 401);
        if ($spec['read'] === 'owner' && $user['role'] !== 'admin') {
            $where['user_id'] = $user['id'];
        }
        if ($parent !== '') {
            $where['parent_id'] = $parent;
            if ($spec['parent']) {
                fetch_record($spec['parent'], $parent, $user);
            }
        } elseif ($spec['parent'] && SCHEMA[$spec['parent']]['read'] !== 'public' && ($user['role'] ?? '') !== 'admin') {
            throw new Problem('Name the parent record.', 400);
        }
        $size = min(100, max(1, (int) ($query['size'] ?? 20)));
        $page = max(1, (int) ($query['page'] ?? 1));
        return store()->find($name, $where, (string) ($query['q'] ?? ''), $size, ($page - 1) * $size) + ['page' => $page, 'size' => $size];
    }
    if ($id === '' && $method === 'POST') {
        allowed($spec['create'], $user) || throw new Problem('Log in with an account that may add this.', $user ? 403 : 401);
        $parent = (string) ($v['parent_id'] ?? '');
        if ($spec['parent']) {
            fetch_record($spec['parent'], $parent, $user);
        }
        $record = ['id' => bin2hex(random_bytes(12)), 'parent_id' => $spec['parent'] ? $parent : '', 'user_id' => $user['id'] ?? '', 'author' => $user['name'] ?? '', 'created_at' => time()] + clean($name, $v);
        store()->insert($name, $record);
        return $record;
    }
    $record = fetch_record($name, $id, $user);
    if ($method === 'GET') {
        return $record;
    }
@@if auth
    if (!$user || ($user['role'] !== 'admin' && !($record['user_id'] && $record['user_id'] === $user['id']))) {
        throw new Problem('Only the author or an administrator can change this.', $user ? 403 : 401);
    }
@@elif !local
    throw new Problem('Records cannot be changed here: this site has no accounts.', 403);
@@end
    if ($method === 'PUT') {
        $values = clean($name, $v + $record);
        store()->update($name, $id, $values);
        return $values + $record;
    }
    if ($method === 'DELETE') {
        store()->delete($name, $id);
        return ['ok' => true];
    }
    throw new Problem('Method not allowed.', 405);
}
@@end

// ---- HTTP ------------------------------------------------------------------------------------------
function json_out(int $status, array $data): void
{
    http_response_code($status);
    header('Content-Type: application/json; charset=utf-8');
    header('Cache-Control: no-store');
    echo json_encode($data, JSON_UNESCAPED_UNICODE | JSON_UNESCAPED_SLASHES | JSON_INVALID_UTF8_SUBSTITUTE);
}

function static_out(string $path): void
{
    $file = realpath(__DIR__ . (str_ends_with($path, '/') ? $path . 'index.html' : (pathinfo($path, PATHINFO_EXTENSION) ? $path : "$path.html")));
    $inside = $file && str_starts_with($file, __DIR__ . DIRECTORY_SEPARATOR) && is_file($file) && !str_ends_with($file, '.php') && basename($file)[0] !== '.';
    http_response_code($inside ? 200 : 404);
    $file = $inside ? $file : __DIR__ . '/404.html';
    $types = ['html' => 'text/html; charset=utf-8', 'css' => 'text/css; charset=utf-8', 'js' => 'text/javascript; charset=utf-8', 'json' => 'application/json', 'webmanifest' => 'application/manifest+json', 'png' => 'image/png', 'jpg' => 'image/jpeg', 'jpeg' => 'image/jpeg', 'svg' => 'image/svg+xml', 'bmp' => 'image/bmp', 'ico' => 'image/x-icon', 'txt' => 'text/plain; charset=utf-8'];
    header('Content-Type: ' . ($types[strtolower(pathinfo($file, PATHINFO_EXTENSION))] ?? 'application/octet-stream'));
    header('Cache-Control: no-cache');
    header('Content-Length: ' . filesize($file));
    if ($_SERVER['REQUEST_METHOD'] !== 'HEAD') {
        readfile($file);
    }
}

function api(string $path): void
{
    [$area, $name, $id] = array_slice(explode('/', $path), 2) + ['', '', ''];
    $method = $_SERVER['REQUEST_METHOD'] === 'HEAD' ? 'GET' : $_SERVER['REQUEST_METHOD'];
    $body = [];
    if ($method !== 'GET') {
        // Browsers cannot send this type across sites without asking first: it stops CSRF.
        if (!str_starts_with($_SERVER['CONTENT_TYPE'] ?? $_SERVER['HTTP_CONTENT_TYPE'] ?? '', 'application/json')) {
            throw new Problem('Send JSON.', 415);
        }
        if ((int) ($_SERVER['CONTENT_LENGTH'] ?? 0) > 2_000_000) {
            throw new Problem('This is too large.', 413);
        }
        $raw = (string) file_get_contents('php://input');
        $body = $raw === '' ? [] : json_decode($raw, true);
        if (!is_array($body) || ($raw !== '' && ltrim($raw)[0] !== '{')) {
            throw new Problem('The JSON is not valid.', 400);
        }
    }
@@if auth
    $user = isset($_COOKIE['sid']) ? read_token((string) $_COOKIE['sid']) : null;
@@elif data
    $user = null;
@@end
    if ($area === 'health') {
        json_out(200, ['ok' => true, 'name' => APP_NAME, 'version' => APP_VERSION]);
@@if auth
    } elseif ($area === 'me') {
        json_out(200, ['user' => public_user($user)]);
    } elseif (($area === 'signup' || $area === 'login') && $method === 'POST') {
        $user = $area === 'signup' ? signup($body) : login($body);
        send_cookie(make_token($user['id']), WEEK);
        json_out(200, ['user' => public_user($user)]);
    } elseif ($area === 'logout' && $method === 'POST') {
        send_cookie('', 0);
        json_out(200, ['ok' => true]);
@@end
@@if data
    } elseif ($area === 'c') {
        json_out($method === 'POST' ? 201 : 200, records($method, $name, $id, $_GET, $body, $user));
@@end
@@if tools
    } elseif ($area === 'tools' && $method === 'POST') {
        try {
            json_out(200, ['output' => run($name, array_map(fn($v) => is_scalar($v) ? (string) $v : '', $body))]);
        } catch (RuntimeException | ValueError $e) {
            throw new Problem($e->getMessage(), 400);
        }
@@end
    } else {
        throw new Problem('Not found.', 404);
    }
}

header_remove('X-Powered-By');
header('X-Content-Type-Options: nosniff');
header('Referrer-Policy: same-origin');
header('X-Frame-Options: SAMEORIGIN');
header("Content-Security-Policy: default-src 'self'; img-src 'self' data: https:; style-src 'self' 'unsafe-inline' https://fonts.googleapis.com; font-src 'self' https://fonts.gstatic.com");
try {
@@if local
    // Only this computer may talk to the app, whatever name it was reached by.
    if (!preg_match('/^(127\.0\.0\.1|localhost)(:\d+)?$/', $_SERVER['HTTP_HOST'] ?? '')) {
        throw new Problem('This app only answers on this computer.', 403);
    }
@@end
    $path = rawurldecode((string) parse_url('http://x' . $_SERVER['REQUEST_URI'], PHP_URL_PATH));
    if (str_contains($path, "\0") || in_array('..', preg_split('#[\\\\/]#', $path), true)) {
        throw new Problem('Bad address.', 400);
    }
    if (str_starts_with($path, '/api/')) {
        api($path);
    } elseif (in_array($_SERVER['REQUEST_METHOD'], ['GET', 'HEAD'], true)) {
        static_out($path);
    } else {
        throw new Problem('Method not allowed.', 405);
    }
} catch (Problem $e) {
    json_out($e->getCode(), ['error' => $e->getMessage()]);
} catch (Throwable $e) {
    error_log((string) $e);
    json_out(500, ['error' => 'Something went wrong on the server.']);
}
