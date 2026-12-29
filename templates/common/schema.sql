-- Tables for @@{app.name|comment} (@@{db.name}). Safe to run more than once.
@@if auth
@@if db.mssql
IF OBJECT_ID('users') IS NULL
@@end
CREATE TABLE @@{?!db.mssql:IF NOT EXISTS }users (
    id         VARCHAR(32)  NOT NULL PRIMARY KEY,
    name       @@{?db.mssql:N}VARCHAR(80)  NOT NULL,
    email      VARCHAR(200) NOT NULL UNIQUE,
    password   VARCHAR(255) NOT NULL,
    role       VARCHAR(16)  NOT NULL,
    created_at BIGINT       NOT NULL
)@@{?db.my: DEFAULT CHARSET=utf8mb4};

@@end
@@for c in collections
@@if db.mssql
IF OBJECT_ID('@@{c.name}') IS NULL
@@end
CREATE TABLE @@{?!db.mssql:IF NOT EXISTS }@@{c.name} (
    id         VARCHAR(32) NOT NULL PRIMARY KEY,
    parent_id  VARCHAR(32) NOT NULL,
    user_id    VARCHAR(32) NOT NULL,
    author     @@{?db.mssql:N}VARCHAR(80) NOT NULL,
    created_at BIGINT      NOT NULL@@{?c.fields:,}
@@for f in c.fields
    @@{f.name} @@{f.sql}@@{?!f.last:,}
@@end
@@if db.my
    @@{?c.fields:,} INDEX @@{c.name}_parent (parent_id, created_at)
) DEFAULT CHARSET=utf8mb4;
@@elif db.mssql
);
IF NOT EXISTS (SELECT 1 FROM sys.indexes WHERE name = '@@{c.name}_parent')
CREATE INDEX @@{c.name}_parent ON @@{c.name} (parent_id, created_at);
@@else
);
CREATE INDEX IF NOT EXISTS @@{c.name}_parent ON @@{c.name} (parent_id, created_at);
@@end

@@end
