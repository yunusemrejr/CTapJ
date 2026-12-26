@echo off
rem Starts @@{app.name|line} on Windows.
setlocal
set "HERE=%~dp0"
@@if !term
cd /d "%HERE%"
@@end
@@if lang.python
where py >nul 2>nul || (echo Please install Python @@{lang.ver} from python.org first. & exit /b 1)
@@if db.server
if not exist "%HERE%.venv" (
  py -3 -m venv "%HERE%.venv" || exit /b 1
  "%HERE%.venv\Scripts\pip" install --quiet -r "%HERE%requirements.txt" || exit /b 1
)
"%HERE%.venv\Scripts\python" "%HERE%main.py" %*
@@else
py -3 "%HERE%main.py" %*
@@end
@@elif node
where node >nul 2>nul || (echo Please install Node.js 24 or newer from nodejs.org first. & exit /b 1)
@@if gui
if not exist node_modules call npm install || exit /b 1
call npm start --silent
@@else
@@if db.server
if not exist "%HERE%node_modules" (pushd "%HERE%" & call npm install --silent & popd)
@@end
node "%HERE%src\main.@@{src}" %*
@@end
@@elif lang.go
where go >nul 2>nul || (echo Please install Go from go.dev first. & exit /b 1)
pushd "%HERE%"
if not exist build mkdir build
@@if gui || db.sql
if not exist go.sum go mod tidy || exit /b 1
@@end
go build -trimpath -o build\@@{app.slug}.exe . || exit /b 1
popd
"%HERE%build\@@{app.slug}.exe" %*
@@elif lang.rust
where cargo >nul 2>nul || (echo Please install Rust from rustup.rs first. & exit /b 1)
pushd "%HERE%"
cargo build --release --quiet || exit /b 1
popd
"%HERE%target\release\@@{app.slug}.exe" %*
@@elif lang.java
where javac >nul 2>nul || (echo Please install a JDK, version 17 or newer, first. & exit /b 1)
@@if db.sql
if not exist "%HERE%lib\*.jar" (echo Download the @@{db.name} JDBC driver into the lib folder first. The address is in run.sh. & exit /b 1)
@@end
javac -encoding UTF-8 -d "%HERE%out" "%HERE%src\app\*.java" || exit /b 1
java -Dapp.root="%HERE%." -cp "%HERE%out;%HERE%lib\*" app.Main %*
@@elif lang.php
where php >nul 2>nul || (echo Please install PHP @@{lang.ver} from windows.php.net first. & exit /b 1)
php "%HERE%@@{?web:src\serve.php}@@{?!web:app.php}" %*
@@else
rem Use the MSYS2 UCRT64 shell, or any setup where cmake and a compiler are on the PATH.
where cmake >nul 2>nul || (echo Please install CMake and a compiler first. MSYS2 has both. & exit /b 1)
cmake -S "%HERE%." -B "%HERE%build" -DCMAKE_BUILD_TYPE=Release >nul || exit /b 1
cmake --build "%HERE%build" --config Release || exit /b 1
set "APP_ROOT=%HERE%."
"%HERE%build\@@{app.slug}.exe" %*
@@end
