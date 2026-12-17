#!/bin/sh
# El primer pedido al LLM que falla se repite una vez. Con un servidor de mentira que corta la conexión,
# contesta 503 o rechaza la clave. Adentro de bicho-build: sh bicho/tools/test_retry.sh base.db
DB=${1:?falta la base}
CLI=${CLI:-out/linux/bicho-cli}
bad=0
try() {  # nombre, qué hace el servidor en cada pedido, qué tiene que salir, cuántos pedidos
  rm -f /tmp/retry.port /tmp/retry.n
  python3 - "$2" <<'PY' &
import http.server, json, os, sys
plan = sys.argv[1].split(",")
n = 0
class H(http.server.BaseHTTPRequestHandler):
    def log_message(self, *a): pass
    def do_POST(self):
        global n
        self.rfile.read(int(self.headers["Content-Length"]))
        what = plan[min(n, len(plan) - 1)]
        n += 1
        open("/tmp/retry.n", "w").write(str(n))
        self.close_connection = True
        if what == "cut": return
        code = 200 if what == "ok" else int(what)
        b = json.dumps({"choices": [{"message": {"content": "hola che"}}]} if code == 200 else {"error": {"message": "no"}}).encode()
        self.send_response(code)
        self.send_header("Content-Length", str(len(b)))
        self.end_headers()
        self.wfile.write(b)
s = http.server.HTTPServer(("127.0.0.1", 0), H)
open("/tmp/retry.tmp", "w").write(str(s.server_port))
os.rename("/tmp/retry.tmp", "/tmp/retry.port")
s.serve_forever()
PY
  pid=$!
  while [ ! -f /tmp/retry.port ]; do sleep 0.05; done
  out=$("$CLI" ask --db "$DB" --provider deepseek --key sk-x --base "http://127.0.0.1:$(cat /tmp/retry.port)" hola 2>&1)
  kill $pid 2>/dev/null; wait $pid 2>/dev/null
  n=$(cat /tmp/retry.n)
  if echo "$out" | grep -q "$3" && [ "$n" = "$4" ]; then echo "ok    $1"
  else echo "FALLA $1 (pedidos: $n)"; echo "$out" | head -5; bad=$((bad + 1)); fi
}
try "se corta una vez: contesta"          cut,ok  "hola che" 2
try "ocupado una vez (503): contesta"     503,ok  "hola che" 2
try "se corta siempre: avisa, tras 2"     cut     "no LLM"   2
try "clave mala (401): no insiste"        401     "no LLM"   1
try "demasiados pedidos (429): no insiste" 429    "no LLM"   1
echo "$bad fallas"
[ $bad = 0 ]
