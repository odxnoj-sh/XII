#!/usr/bin/env python3
import re, ssl, sys
from pathlib import Path

pem = Path(sys.argv[1]).read_text()
certs = re.findall(r'-----BEGIN CERTIFICATE-----.*?-----END CERTIFICATE-----', pem, re.S)
Path(sys.argv[2]).write_bytes(b''.join(map(ssl.PEM_cert_to_DER_cert, certs)))
print(len(certs), 'certificates')
