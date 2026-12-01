// O envio do código por email, pelo Resend (a API REST, sem bibliotecas).
//
// Em desenvolvimento (DESENVOLVIMENTO=1, no .dev.vars), o código não sai: vai
// para a consola do wrangler dev, para se ensaiar a entrada sem emails.

import { esc } from "./util.js";

const ASSUNTOS = {
  entrar: "O seu código de entrada no Pulso",
  criar: "O seu código para criar a conta no Pulso",
  mudar_email: "O seu código para mudar o email no Pulso",
};

const RAZOES = {
  entrar: "Pediu para entrar no Pulso.",
  criar: "Pediu para criar uma conta no Pulso.",
  mudar_email: "Pediu para passar a usar este email na sua conta do Pulso.",
};

// Devolve verdadeiro se o Resend aceitou. Uma falha da rede, um 429 ou um 5xx
// tentam-se outra vez, com a mesma chave de idempotência: nunca chegam dois.
export async function enviarCodigo(env, email, codigo, finalidade, idempotencia) {
  if (env.DESENVOLVIMENTO === "1") {
    console.log(`[desenvolvimento] código para ${email} (${finalidade}): ${codigo}`);
    return true;
  }
  const texto =
    `${RAZOES[finalidade]}\n\n` +
    `O seu código: ${codigo}\n\n` +
    `Vale 10 minutos, só no browser em que o pediu.\n\n` +
    `Se não pediu este código, ignore esta mensagem: sem ele, ninguém entra.\n\n` +
    `Pulso · fabiotec.pt`;
  const html =
    `<div style="font-family:Arial,Helvetica,sans-serif;font-size:15px;line-height:1.6;color:#1b2533">` +
    `<p>${esc(RAZOES[finalidade])}</p>` +
    `<p>O seu código:</p>` +
    `<p style="font-family:'Courier New',monospace;font-size:28px;letter-spacing:6px;font-weight:bold;margin:8px 0 16px">${esc(codigo)}</p>` +
    `<p>Vale 10 minutos, só no browser em que o pediu.</p>` +
    `<p style="color:#5a6779">Se não pediu este código, ignore esta mensagem: sem ele, ninguém entra.</p>` +
    `<p style="color:#5a6779;font-size:12px">Pulso · fabiotec.pt</p></div>`;

  const corpo = JSON.stringify({
    from: env.REMETENTE,
    to: [email],
    subject: ASSUNTOS[finalidade],
    text: texto,
    html,
  });
  for (let tentativa = 0; tentativa < 3; tentativa++) {
    let r;
    try {
      r = await fetch("https://api.resend.com/emails", {
        method: "POST",
        headers: {
          Authorization: `Bearer ${env.RESEND_API_KEY}`,
          "Content-Type": "application/json",
          "Idempotency-Key": idempotencia,
        },
        body: corpo,
      });
    } catch (e) {
      console.log(`resend: falha da rede (${e.message})`);
      await new Promise((ok) => setTimeout(ok, 500 * (tentativa + 1)));
      continue;
    }
    if (r.ok) {
      const { id } = await r.json();
      console.log(`resend: enviado (${id})`);
      return true;
    }
    console.log(`resend: HTTP ${r.status} ${await r.text()}`);
    if (r.status !== 429 && r.status < 500) return false;
    const espera = Number(r.headers.get("retry-after")) || tentativa + 1;
    await new Promise((ok) => setTimeout(ok, Math.min(espera, 3) * 1000));
  }
  return false;
}
