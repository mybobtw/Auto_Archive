# Create a self-signed code-signing certificate in CurrentUser\My (skipped if it already exists).
# A self-signed certificate is NOT trusted on other machines. For public release, use a certificate
# issued by a trusted CA and change $Subject in sign.ps1 to that certificate's subject.
$Subject = 'CN=AutoArchive Self-Signed'
$c = Get-ChildItem Cert:\CurrentUser\My | Where-Object { $_.Subject -eq $Subject } | Select-Object -First 1
if (-not $c) {
    $c = New-SelfSignedCertificate -Type CodeSigningCert -Subject $Subject -CertStoreLocation Cert:\CurrentUser\My `
        -KeyAlgorithm RSA -KeyLength 3072 -HashAlgorithm SHA256 -NotAfter (Get-Date).AddYears(5)
    Write-Host "Certificate created: $($c.Thumbprint)"
} else {
    Write-Host "Certificate exists: $($c.Thumbprint)"
}
