# Builds a small image that serves @@{app.name|comment} on port @@{port}.
@@if lang.python
FROM python:@@{lang.ver}-slim
WORKDIR /app
COPY requirements.txt .
RUN pip install --no-cache-dir -r requirements.txt
COPY . .
CMD ["python", "main.py"]
@@elif node
@@if lang.ts
FROM node:24-slim
@@else
FROM node:@@{lang.ver}-slim
@@end
WORKDIR /app
COPY package.json .
RUN npm install --omit=dev
COPY . .
CMD ["node", "src/main.@@{src}"]
@@elif lang.go
FROM golang:@@{lang.ver} AS build
WORKDIR /src
COPY . .
RUN go mod tidy && CGO_ENABLED=0 go build -trimpath -ldflags "-s -w" -o /server .
FROM alpine:3
WORKDIR /app
COPY --from=build /server .
COPY public public
@@if db.sql
COPY database database
@@end
CMD ["./server"]
@@elif lang.rust
FROM rust:@@{lang.ver} AS build
WORKDIR /src
COPY . .
RUN cargo build --release
FROM debian:stable-slim
WORKDIR /app
COPY --from=build /src/target/release/@@{app.slug} server
COPY public public
@@if db.sql
COPY database database
@@end
CMD ["./server"]
@@elif lang.java
FROM eclipse-temurin:@@{lang.ver}-jdk
RUN apt-get update && apt-get install -y --no-install-recommends curl && rm -rf /var/lib/apt/lists/*
WORKDIR /app
COPY . .
CMD ["./run.sh"]
@@elif lang.php
FROM php:@@{lang.ver}-apache
@@if db.postgres
RUN apt-get update && apt-get install -y --no-install-recommends libpq-dev && docker-php-ext-install pdo_pgsql && rm -rf /var/lib/apt/lists/*
@@elif db.my
RUN docker-php-ext-install pdo_mysql
@@elif db.mssql
RUN pecl install sqlsrv pdo_sqlsrv && docker-php-ext-enable sqlsrv pdo_sqlsrv
@@end
RUN a2enmod rewrite && sed -i 's#/var/www/html#/app/public#; s/80>/@@{port}>/' /etc/apache2/sites-available/000-default.conf && sed -i 's/^Listen 80$/Listen @@{port}/' /etc/apache2/ports.conf && printf '<Directory /app/public>\nAllowOverride All\nRequire all granted\n</Directory>\n' > /etc/apache2/conf-enabled/app.conf
WORKDIR /app
COPY . .
RUN mkdir -p data && chown www-data data
@@else
FROM debian:stable-slim AS build
RUN apt-get update && apt-get install -y --no-install-recommends build-essential cmake pkg-config@@{?db.sqlite: libsqlite3-dev}@@{?db.odbc: unixodbc-dev} && rm -rf /var/lib/apt/lists/*
WORKDIR /src
COPY . .
RUN cmake -S . -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build
FROM debian:stable-slim
RUN apt-get update && apt-get install -y --no-install-recommends ca-certificates@@{?db.sqlite: libsqlite3-0}@@{?db.odbc: unixodbc}@@{?db.postgres: odbc-postgresql}@@{?db.my: odbc-mariadb} && rm -rf /var/lib/apt/lists/*
WORKDIR /app
COPY --from=build /src/build/@@{app.slug} server
COPY public public
@@if db.sql
COPY database database
@@end
CMD ["./server"]
@@end
ENV APP_HOST=0.0.0.0 APP_PORT=@@{port}
EXPOSE @@{port}
