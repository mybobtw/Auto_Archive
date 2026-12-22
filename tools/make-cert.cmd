@echo off
setlocal
rem Create a self-signed code-signing certificate in CurrentUser\My (skipped if it already exists).
rem A self-signed certificate is NOT trusted on other machines. For public release, use a certificate
rem issued by a trusted CA and change the subject name in build.cmd to that certificate's subject.
set "CN=AutoArchive Self-Signed"
certutil -user -store My "%CN%" >nul 2>&1 && (echo Certificate exists: & certutil -user -store My "%CN%" & exit /b 0)
certreq -new -user -q -f "%~dp0make-cert.inf" "%TEMP%\AutoArchive-cert.cer" || exit /b 1
del "%TEMP%\AutoArchive-cert.cer"
certutil -user -store My "%CN%"
