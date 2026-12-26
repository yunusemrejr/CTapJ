<?php
// Storage. The rest of the app only calls the methods of Store.
@@if db.file
// Records live in one JSON file per collection inside data/. A lock file keeps requests
// that arrive at the same time from overwriting each other.
@@else
// SQL is built from the SCHEMA table below; values always travel as parameters.
@@end
declare(strict_types=1);

/** Collections: fields as [name, type, required], access rules and the parent collection. */
const SCHEMA = [
@@for c in collections
    '@@{c.name}' => ['read' => '@@{c.read}', 'create' => '@@{c.create}', 'parent' => '@@{c.parent}', 'fields' => [
@@for f in c.fields
        ['@@{f.name}', '@@{f.type}', @@{?f.required:true}@@{?!f.required:false}],
@@end
    ]],
@@end
];
@@if db.sql

/** @return list<string> */
function columns(string $name): array
{
@@if auth
    if ($name === 'users') {
        return ['id', 'name', 'email', 'password', 'role', 'created_at'];
    }
@@end
    return ['id', 'parent_id', 'user_id', 'author', 'created_at', ...array_column(SCHEMA[$name]['fields'], 0)];
}
@@end
@@if db.file

final class Store
{
    /** @var resource */
    private $lock;
    private array $data = [];

    public function __construct()
    {
        is_dir(DATA) || mkdir(DATA, 0755, true);
        $this->lock = fopen(DATA . '/.lock', 'c');
        flock($this->lock, LOCK_EX);  // released when the request ends
    }

    private function load(string $name): array
    {
        $file = DATA . "/$name.json";
        return $this->data[$name] ??= is_file($file) ? json_decode((string) file_get_contents($file), true) : [];
    }

    private function save(string $name): void
    {
        $file = DATA . "/$name.json";
        file_put_contents("$file.tmp", json_encode(array_values($this->data[$name]), JSON_UNESCAPED_UNICODE | JSON_THROW_ON_ERROR));
        rename("$file.tmp", $file);
    }

    /** Newest first. $where: exact matches; $q: text that any field may contain. */
    public function find(string $name, array $where, string $q = '', int $limit = 1, int $offset = 0): array
    {
        $hits = array_reverse($this->load($name));
        foreach ($where as $k => $v) {
            $hits = array_filter($hits, fn($r) => ($r[$k] ?? null) === $v);
        }
        if ($q !== '') {
            $fields = array_column(SCHEMA[$name]['fields'], 0);
            $hits = array_filter($hits, fn($r) => array_any_field($r, $fields, $q));
        }
        return ['items' => array_slice(array_values($hits), $offset, $limit), 'total' => count($hits)];
    }

    public function insert(string $name, array $record): void
    {
        $this->load($name);
        $this->data[$name][] = $record;
        $this->save($name);
    }

    public function update(string $name, string $id, array $values): void
    {
        $this->data[$name] = array_map(fn($r) => $r['id'] === $id ? $values + $r : $r, $this->load($name));
        $this->save($name);
    }

    /** Deletes a record and everything that belongs to it. */
    public function delete(string $name, string $id): void
    {
        foreach (SCHEMA as $child => $spec) {
            if ($spec['parent'] === $name) {
                foreach ($this->load($child) as $r) {
                    if ($r['parent_id'] === $id) {
                        $this->delete($child, $r['id']);
                    }
                }
            }
        }
        $this->data[$name] = array_filter($this->load($name), fn($r) => $r['id'] !== $id);
        $this->save($name);
    }
}

function array_any_field(array $record, array $fields, string $q): bool
{
    foreach ($fields as $f) {
        if (mb_stripos((string) ($record[$f] ?? ''), $q) !== false) {
            return true;
        }
    }
    return false;
}
@@else

final class Store
{
    private PDO $db;

    public function __construct()
    {
@@if db.sqlite
        is_dir(DATA) || mkdir(DATA, 0755, true);
        $this->db = new PDO('sqlite:' . DATA . '/app.db');
        $this->db->exec('PRAGMA journal_mode = WAL');
        $this->db->exec('PRAGMA busy_timeout = 5000');
        $this->db->exec((string) file_get_contents(ROOT . '/database/schema.sql'));
@@else
        [$host, $port, $name] = [config('db_host', '@@{db.host}'), config('db_port', '@@{db.port}'), config('db_name', '@@{db.database}')];
@@if db.postgres
        $dsn = "pgsql:host=$host;port=$port;dbname=$name";
@@elif db.my
        $dsn = "mysql:host=$host;port=$port;dbname=$name;charset=utf8mb4";
@@else
        $dsn = "sqlsrv:Server=$host,$port;Database=$name;TrustServerCertificate=1";
@@end
        $this->db = new PDO($dsn, config('db_user', '@@{db.user}'), config('db_password'));
@@end
        $this->db->setAttribute(PDO::ATTR_ERRMODE, PDO::ERRMODE_EXCEPTION);
    }

    private function query(string $sql, array $args = []): array
    {
        $s = $this->db->prepare($sql);
        $s->execute(array_map(fn($v) => is_bool($v) ? (int) $v : $v, $args));
        return $s->columnCount() ? $s->fetchAll(PDO::FETCH_ASSOC) : [];
    }

    /** Newest first. $where: exact matches; $q: text that any field may contain. */
    public function find(string $name, array $where, string $q = '', int $limit = 1, int $offset = 0): array
    {
        $fields = SCHEMA[$name]['fields'] ?? [];
        $tests = array_map(fn($k) => "$k = ?", array_keys($where));
        $args = array_values($where);
        $text = array_column(array_filter($fields, fn($f) => $f[1] !== 'number' && $f[1] !== 'bool'), 0);
        if ($q !== '' && $text) {
            $tests[] = '(' . implode(' OR ', array_map(fn($c) => "LOWER($c) LIKE ?", $text)) . ')';
            $args = [...$args, ...array_fill(0, count($text), '%' . mb_strtolower($q) . '%')];
        }
        $cond = $tests ? ' WHERE ' . implode(' AND ', $tests) : '';
        $total = (int) array_values($this->query("SELECT COUNT(*) FROM $name$cond", $args)[0])[0];
@@if db.mssql
        $page = "OFFSET $offset ROWS FETCH NEXT $limit ROWS ONLY";
@@else
        $page = "LIMIT $limit OFFSET $offset";
@@end
        $items = $this->query('SELECT ' . implode(', ', columns($name)) . " FROM $name$cond ORDER BY created_at DESC, id DESC $page", $args);
        foreach ($items as &$r) {
            $r['created_at'] = (int) $r['created_at'];
            foreach ($fields as [$f, $type]) {
                if ($type === 'bool') {
                    $r[$f] = (bool) $r[$f];
                } elseif ($type === 'number' && $r[$f] !== null) {
                    $r[$f] = (float) $r[$f];
                }
            }
        }
        return ['items' => $items, 'total' => $total];
    }

    public function insert(string $name, array $record): void
    {
        $cols = columns($name);
        $this->query("INSERT INTO $name (" . implode(', ', $cols) . ') VALUES (' . implode(', ', array_fill(0, count($cols), '?')) . ')', array_map(fn($c) => $record[$c] ?? null, $cols));
    }

    public function update(string $name, string $id, array $values): void
    {
        $values = array_intersect_key($values, array_flip(columns($name)));
        if ($values) {
            $this->query("UPDATE $name SET " . implode(', ', array_map(fn($k) => "$k = ?", array_keys($values))) . ' WHERE id = ?', [...array_values($values), $id]);
        }
    }

    /** Deletes a record and everything that belongs to it. */
    public function delete(string $name, string $id): void
    {
        foreach (SCHEMA as $child => $spec) {
            if ($spec['parent'] === $name) {
                foreach ($this->find($child, ['parent_id' => $id], '', 100000)['items'] as $r) {
                    $this->delete($child, $r['id']);
                }
            }
        }
        $this->query("DELETE FROM $name WHERE id = ?", [$id]);
    }
}
@@end
