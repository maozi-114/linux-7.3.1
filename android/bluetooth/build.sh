#!/bin/bash
set -euo pipefail
out=$(realpath "$1")
signer=$2
cd "$(dirname "$0")"
aapt2 compile --dir res -o "$out/bt-res.zip"
aapt2 link -I /usr/share/android-framework-res/framework-res.apk --manifest AndroidManifest.xml -o "$out/bt-unsigned.apk" "$out/bt-res.zip"
umask 077
certdir="$HOME/.local/share/uws6152-rro"
mkdir -p "$certdir"
if [[ ! -e "$certdir/signing.p12" ]]; then
    openssl rand -hex -out "$certdir/password" 32
    keytool -genkeypair -alias watch-rro -keystore "$certdir/signing.p12" -storepass:file "$certdir/password" -keyalg RSA -keysize 3072 -validity 10000 -dname 'CN=UWS6152 local resource overlay' -noprompt
fi
java -jar "$signer" sign --ks "$certdir/signing.p12" --ks-pass "file:$certdir/password" --out "$out/WatchBluetooth.apk" "$out/bt-unsigned.apk"
java -jar "$signer" verify "$out/WatchBluetooth.apk"
