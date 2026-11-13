// O que serve a todos: os segredos, os cookies, os limites e as respostas.

export const MINUTO = 60 * 1000;
export const HORA = 60 * MINUTO;
export const DIA = 24 * HORA;

// ---------------------------------------------------------------------------
//  Segredos
// ---------------------------------------------------------------------------

export async function sha256(texto) {
  const bytes = await crypto.subtle.digest("SHA-256", new TextEncoder().encode(texto));
  return [...new Uint8Array(bytes)].map((b) => b.toString(16).padStart(2, "0")).join("");
}

// Um texto aleatório em base64url: 32 bytes para cookies, menos para ids.
export function aleatorio(bytes = 32) {
  const b = crypto.getRandomValues(new Uint8Array(bytes));
  return btoa(String.fromCharCode(...b)).replace(/\+/g, "-").replace(/\//g, "_").replace(/=+$/, "");
}

// Um id curto, só minúsculas e algarismos, para endereços.
export function idCurto(tamanho = 12) {
  const alfabeto = "abcdefghijkmnpqrstuvwxyz23456789";
  const b = crypto.getRandomValues(new Uint8Array(tamanho));
  return [...b].map((x) => alfabeto[x % 32]).join("");
}

// Seis algarismos, sem viés.
export function codigoDeSeisAlgarismos() {
  const limite = Math.floor(0xffffffff / 1000000) * 1000000;
  let r;
  do r = crypto.getRandomValues(new Uint32Array(1))[0];
  while (r >= limite);
  return String(r % 1000000).padStart(6, "0");
}

// ---------------------------------------------------------------------------
//  Cookies
// ---------------------------------------------------------------------------

export const COOKIE_DA_SESSAO = "__Host-pulso";
export const COOKIE_DO_PEDIDO = "__Host-pulso-pedido";

export function lerCookie(pedido, nome) {
  const cabecalho = pedido.headers.get("Cookie") || "";
  for (const parte of cabecalho.split(";")) {
    const i = parte.indexOf("=");
    if (i > 0 && parte.slice(0, i).trim() === nome) return parte.slice(i + 1).trim();
  }
  return null;
}

// __Host-: só neste anfitrião, só por HTTPS, sem Domain. Strict: o fabiotec.pt
// é o mesmo site, por isso a ligação "Área de cliente" leva o cookie.
export function cookie(nome, valor, maxIdadeS) {
  return `${nome}=${valor}; Path=/; Secure; HttpOnly; SameSite=Strict; Max-Age=${maxIdadeS}`;
}

// ---------------------------------------------------------------------------
//  Pedidos
// ---------------------------------------------------------------------------

// Um POST só se aceita vindo de uma página deste mesmo site.
export function origemValida(pedido) {
  return pedido.headers.get("Origin") === new URL(pedido.url).origin;
}

export function ipDe(pedido) {
  return pedido.headers.get("CF-Connecting-IP") || "local";
}

export async function lerFormulario(pedido) {
  const tipo = pedido.headers.get("Content-Type") || "";
  if (!tipo.startsWith("application/x-www-form-urlencoded") && !tipo.startsWith("multipart/form-data")) {
    return new Map();
  }
  const f = await pedido.formData();
  const m = new Map();
  for (const [k, v] of f) if (typeof v === "string") m.set(k, v);
  return m;
}

// O email como foi escrito, só sem espaços nas pontas e em minúsculas, que é
// como os servidores de email o tratam na prática. Nada se interpreta nem se
// sugere.
export function normalizarEmail(texto) {
  const e = (texto || "").trim().toLowerCase();
  if (e.length > 254 || !/^[^\s@]+@[^\s@]+\.[^\s@]+$/.test(e)) return null;
  return e;
}

// Para onde voltar depois de entrar: só uma página de um dispositivo.
export function voltaValida(texto) {
  return typeof texto === "string" && /^\/d\/[a-z0-9]{12}\/$/.test(texto) ? texto : null;
}

// ---------------------------------------------------------------------------
//  Limites por hora
// ---------------------------------------------------------------------------

// Conta mais um e diz se ainda cabe no máximo.
export async function dentroDoLimite(env, chave, maximo) {
  const janela = Math.floor(Date.now() / HORA);
  const r = await env.BD.prepare(
    `INSERT INTO limites (chave, janela, contagem) VALUES (?1, ?2, 1)
     ON CONFLICT(chave) DO UPDATE SET
       contagem = CASE WHEN janela = excluded.janela THEN contagem + 1 ELSE 1 END,
       janela = excluded.janela
     RETURNING contagem`,
  ).bind(chave, janela).first();
  return r.contagem <= maximo;
}

// ---------------------------------------------------------------------------
//  Respostas
// ---------------------------------------------------------------------------

// As páginas não carregam nada de fora, e não se deixam meter noutras.
const POLITICA =
  "default-src 'none'; style-src 'self'; script-src 'self'; font-src 'self'; img-src 'self' data:; " +
  "form-action 'self'; frame-ancestors 'none'; base-uri 'none'";

export function cabecalhosDaPagina(extra = {}) {
  return {
    "Content-Type": "text/html; charset=utf-8",
    "Content-Security-Policy": POLITICA,
    "X-Content-Type-Options": "nosniff",
    "Referrer-Policy": "same-origin",
    "Cache-Control": "no-store",
    ...extra,
  };
}

export function redirecionar(para, cookies = []) {
  const h = new Headers({ Location: para, "Cache-Control": "no-store" });
  for (const c of cookies) h.append("Set-Cookie", c);
  return new Response(null, { status: 303, headers: h });
}

export function respostaJson(codigo, objeto) {
  return new Response(JSON.stringify(objeto), {
    status: codigo,
    headers: { "Content-Type": "application/json; charset=utf-8", "Cache-Control": "no-store" },
  });
}

// O texto que vem de fora vai sempre escapado.
export function esc(texto) {
  return String(texto ?? "")
    .replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;")
    .replace(/"/g, "&quot;").replace(/'/g, "&#39;");
}

// "Firefox no Windows", a partir do User-Agent, para a lista das sessões.
export function aparelhoDe(pedido) {
  const ua = pedido.headers.get("User-Agent") || "";
  const browser = /Edg\//.test(ua) ? "Edge" : /OPR\//.test(ua) ? "Opera" : /Firefox\//.test(ua) ? "Firefox"
    : /Chrome\//.test(ua) ? "Chrome" : /Safari\//.test(ua) ? "Safari" : "Browser";
  const sistema = /Android/.test(ua) ? "Android" : /iPhone|iPad/.test(ua) ? "iOS" : /Windows/.test(ua) ? "Windows"
    : /Mac OS X/.test(ua) ? "macOS" : /Linux/.test(ua) ? "Linux" : "outro sistema";
  return `${browser} no ${sistema}`;
}

// "há 3 min", "às 14:05 de 12/11": sempre na hora de Lisboa.
export function quando(ms) {
  if (ms == null) return "nunca";
  const d = Date.now() - ms;
  if (d < MINUTO) return "agora mesmo";
  if (d < HORA) return `há ${Math.floor(d / MINUTO)} min`;
  const f = new Intl.DateTimeFormat("pt-PT", {
    timeZone: "Europe/Lisbon", day: "2-digit", month: "2-digit", hour: "2-digit", minute: "2-digit",
  }).formatToParts(new Date(ms));
  const p = Object.fromEntries(f.map((x) => [x.type, x.value]));
  return `às ${p.hour}:${p.minute} de ${p.day}/${p.month}`;
}
