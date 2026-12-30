"""A throwaway website for the touch-screen test build. Never use it for the real TVs.

Runs the real portal code with made-up pictures and messages, behind HTTPS and a random
password, and writes include/test_portal.h (ignored by Git) for cyd_st7789_ui_test.
Only the /device/ routes answer, so the website itself isn't exposed.

    python firmware/tools/ui_portal.py --address <this computer's address on the TV's network>

To test a wireless update, add --publish <build> --number <version>. It is signed with a
throwaway key that only this test build accepts, and the running test website offers it.

Write one word to the control file it names to make the next sent message fail:
"before" (no answer, not saved), "after" (saved, but no answer) or "busy" (503).
"""
import argparse
import base64
import datetime
import hmac
import ipaddress
import os
import secrets
import ssl
import sys
import tempfile
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

HERE = Path(__file__).resolve().parent
USER = "tv-local"


def certificate(address, folder):
    from cryptography import x509
    from cryptography.hazmat.primitives import hashes, serialization
    from cryptography.hazmat.primitives.asymmetric import rsa

    key = rsa.generate_private_key(public_exponent=65537, key_size=2048)
    # The TV compares the plain address with the name, so the address goes there.
    name = x509.Name([x509.NameAttribute(x509.NameOID.COMMON_NAME, address)])
    now = datetime.datetime.now(datetime.timezone.utc)
    cert = (x509.CertificateBuilder().subject_name(name).issuer_name(name).public_key(key.public_key())
            .serial_number(x509.random_serial_number()).not_valid_before(now - datetime.timedelta(days=2))
            .not_valid_after(now + datetime.timedelta(days=14))
            .add_extension(x509.BasicConstraints(ca=True, path_length=None), critical=True)
            .sign(key, hashes.SHA256()))
    pem = cert.public_bytes(serialization.Encoding.PEM).decode()
    path = Path(folder) / "server.pem"
    path.touch(mode=0o600)
    path.write_text(key.private_bytes(serialization.Encoding.PEM, serialization.PrivateFormat.PKCS8,
                                      serialization.NoEncryption()).decode() + pem)
    return path, pem


def update_key(folder):
    from cryptography.hazmat.primitives import serialization
    from cryptography.hazmat.primitives.asymmetric import ec

    path = folder / "update.pem"
    if not path.exists():
        path.touch(mode=0o600)
        path.write_bytes(ec.generate_private_key(ec.SECP256R1()).private_bytes(
            serialization.Encoding.PEM, serialization.PrivateFormat.PKCS8, serialization.NoEncryption()))
    key = serialization.load_pem_private_key(path.read_bytes(), password=None)
    return key, key.public_key().public_bytes(serialization.Encoding.PEM,
                                              serialization.PublicFormat.SubjectPublicKeyInfo).decode()


def publish(folder, binary, number):
    """The same manifest as release.py, for a test build with a throwaway key."""
    import hashlib
    from cryptography.hazmat.primitives import hashes
    from cryptography.hazmat.primitives.asymmetric import ec

    data = binary.read_bytes()
    digest = hashlib.sha256(data).hexdigest()
    message = f"MINITV1\n{USER}\ncyd-st7789-4m-v1\n{number}\n{len(data)}\n{digest}\n".encode()
    target = folder / "firmware" / USER
    target.mkdir(parents=True, exist_ok=True)
    (target / f"{digest}.bin").write_bytes(data)
    signature = update_key(folder)[0].sign(message, ec.ECDSA(hashes.SHA256())).hex().encode()
    (target / "new").write_bytes(message + signature + b"\n")
    (target / "new").replace(target / "manifest.txt")
    print("Published test update", number)


def quoted(name, text):
    return f"#define {name} \\\n" + " \\\n".join(f'  "{line}\\n"' for line in text.strip().splitlines()) + "\n"


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--address", required=True, type=lambda text: str(ipaddress.ip_address(text)))
    parser.add_argument("--port", type=int, default=8443)
    parser.add_argument("--folder", type=Path, default=None, help="keep the certificate, password and data here")
    parser.add_argument("--fonts", type=Path, help="folder with the two card fonts, if they aren't installed")
    parser.add_argument("--publish", type=Path, help="offer this build as an update, then stop")
    parser.add_argument("--number", type=int)
    options = parser.parse_args()
    folder = options.folder or Path(tempfile.mkdtemp(prefix="mini-tv-ui-"))
    folder.mkdir(mode=0o700, parents=True, exist_ok=True)

    if options.publish:
        publish(folder, options.publish, options.number)
        return

    saved = folder / "password"
    if saved.exists() and (folder / "server.pem").exists():  # Same details, so the TV needn't be flashed again.
        password = saved.read_text()
        pem = (folder / "server.pem").read_text()
        cert, pem = folder / "server.pem", pem[pem.index("-----BEGIN CERTIFICATE"):]
    else:
        password = secrets.token_hex(16)
        saved.touch(mode=0o600)
        saved.write_text(password)
        cert, pem = certificate(options.address, folder)
    header = HERE.parent / "include" / "test_portal.h"
    header.write_text(
        "#pragma once\n// Written by tools/ui_portal.py. Throwaway values, ignored by Git.\n"
        f'#define TEST_PORTAL_HOST "{options.address}"\n#define TEST_PORTAL_PORT {options.port}\n'
        f'#define TEST_PORTAL_PASSWORD "{password}"\n'
        + quoted("TEST_PORTAL_CERTIFICATE", pem) + quoted("TEST_PORTAL_UPDATE_KEY", update_key(folder)[1]))

    os.environ.update(DEVICE_HEARTBEATS_ENABLED="true", LOCAL_TIMEZONE="America/New_York", FIRMWARE_DIR=str((folder / "firmware").resolve()),
                      REMOTE_TIMEZONE="America/Chicago")
    sys.path.insert(0, str(HERE.parents[1] / "homelab" / "portal"))
    import cards
    if options.fonts:
        cards.TEXT_FONTS = [options.fonts / "LiberationSerif-BoldItalic.ttf"]
        cards.EMOJI_FONTS = [options.fonts / "NotoColorEmoji.ttf"]
    import preview  # Fills a temporary folder with sample pictures and messages.
    import store

    app, control = preview.portal.app, folder / "control"
    app.before_request_funcs[None].remove(preview.demo_session)
    data = preview.portal.DATA_DIR
    store.save_weather(data, "tv-local", 41, "rain", 14400)
    store.save_weather(data, "tv-remote", 58, "clear", 14400)
    expected = "Basic " + base64.b64encode(f"{USER}:{password}".encode()).decode()

    class Handler(BaseHTTPRequestHandler):
        protocol_version = "HTTP/1.1"
        timeout = 75  # NGINX closes unused connections at about this age.

        def answer(self):
            length = int(self.headers.get("Content-Length") or 0)
            if length > 8192:
                self.close_connection = True
                return self.reply(413, b"", {})
            body = self.rfile.read(length)
            if not hmac.compare_digest(self.headers.get("Authorization", ""), expected):
                return self.reply(401, b"", {})
            if not self.path.startswith("/device/"):
                return self.reply(404, b"", {})
            fault = ""
            if self.command == "POST" and self.path.startswith("/device/messages?") and control.exists():
                fault = control.read_text().strip()
                control.unlink()
                print("FAULT", fault, flush=True)
            if fault == "busy":
                return self.reply(503, b"", {})
            if fault == "before":
                self.close_connection = True
                return None
            # The identity comes from the login above, never from what the TV sent.
            result = app.test_client().open(self.path, method=self.command, data=body,
                                            headers={"X-Mini-TV-User": USER, "X-Forwarded-Proto": "https"})
            if fault == "after":
                self.close_connection = True
                return None
            keep = {name: value for name, value in result.headers.items() if name.startswith("X-") or name == "Content-Type"}
            return self.reply(result.status_code, result.data, keep)

        def reply(self, code, body, headers):
            self.send_response(code)
            for name, value in headers.items():
                self.send_header(name, value)
            if code != 204:
                self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)

        do_GET = do_POST = answer

        def log_message(self, form, *values):
            print(datetime.datetime.now().strftime("%H:%M:%S"), form % values, flush=True)

    server = ThreadingHTTPServer((options.address, options.port), Handler)
    context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    context.load_cert_chain(cert)
    server.socket = context.wrap_socket(server.socket, server_side=True, do_handshake_on_connect=False)
    print(f"Ready. Data: {data}  Control file: {control}", flush=True)
    server.serve_forever()


if __name__ == "__main__":
    main()
