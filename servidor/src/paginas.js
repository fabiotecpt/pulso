// As páginas, em HTML feito aqui: sem bibliotecas e sem nada de fora. Todo o
// texto que não é nosso passa pelo esc().

import { esc, quando } from "./util.js";

function pagina({ titulo, corpo, largo = false, centro = true, script = false }) {
  return `<!doctype html>
<html lang="pt-PT">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<meta name="robots" content="noindex">
<meta name="color-scheme" content="dark">
<title>${esc(titulo)} · Pulso</title>
<link rel="stylesheet" href="/estatico/estilo.css">
${script ? '<script src="/estatico/entrar.js" defer></script>' : ""}
</head>
<body${centro ? ' class="centro"' : ""}>
<main class="wrap${largo ? " largo" : ""}">
<div class="eyebrow"><a href="/">Pulso</a></div>
${corpo}
<footer>Pulso · <a href="https://fabiotec.pt">fabiotec.pt</a></footer>
</main>
</body>
</html>`;
}

function aviso(texto, tipo = "erro") {
  return texto ? `<p class="aviso ${tipo}" role="${tipo === "erro" ? "alert" : "status"}">${esc(texto)}</p>` : "";
}

// ---------------------------------------------------------------------------
//  A entrada
// ---------------------------------------------------------------------------

export function paginaEntrar({ email = "", erro = "", volta = null }) {
  return pagina({
    titulo: "Entrar",
    corpo: `
<h1>Entrar</h1>
<p class="sub">Se já tem conta, introduza o seu email e receberá um código de utilização única.</p>
<form class="painel" method="post" action="/entrar">
  ${volta ? `<input type="hidden" name="volta" value="${esc(volta)}">` : ""}
  <div class="campo">
    <label for="email">Email</label>
    <input id="email" name="email" type="email" autocomplete="email" required value="${esc(email)}" autofocus>
  </div>
  ${aviso(erro)}
  <button type="submit">Enviar código</button>
</form>
<p class="sub">Primeira vez? <a href="/criar">Crie uma nova conta.</a></p>`,
  });
}

export function paginaCriar({ email = "", codigoEcra = "", erro = "" }) {
  return pagina({
    titulo: "Criar conta",
    script: true,
    corpo: `
<h1>Criar conta</h1>
<p class="sub">Precisa do código de 6 caracteres que aparece no ecrã do seu Pulso.</p>
<form class="painel" method="post" action="/criar">
  <div class="campo">
    <label for="email">Email</label>
    <input id="email" name="email" type="email" autocomplete="email" required value="${esc(email)}" autofocus>
  </div>
  <div class="campo">
    <label for="codigo_ecra">Código do ecrã</label>
    <input id="codigo_ecra" name="codigo_ecra" class="codigo" type="text" required autocomplete="off"
           autocapitalize="characters" spellcheck="false" data-tamanho="6" value="${esc(codigoEcra)}">
  </div>
  ${aviso(erro)}
  <button type="submit">Continuar</button>
</form>
<p class="sub">Já tem conta? <a href="/entrar">Entrar</a>.</p>`,
  });
}

const CORRIGIR = { entrar: "/entrar", criar: "/criar", mudar_email: "/conta" };

export function paginaCodigo({ email, finalidade, erro = "", info = "", reenviarEm }) {
  const frase =
    finalidade === "entrar"
      ? `Se este email tiver conta, enviámos um código de 6 algarismos para <b>${esc(email)}</b>.`
      : `Enviámos um código de 6 algarismos para <b>${esc(email)}</b>.`;
  return pagina({
    titulo: "Código",
    script: true,
    corpo: `
<h1>Introduza o código</h1>
<p class="sub">${frase} Vale 10 minutos. <a href="${CORRIGIR[finalidade]}">Não é este? Corrigir</a></p>
<form class="painel" method="post" action="/codigo">
  <div class="campo">
    <label for="codigo">Código</label>
    <input id="codigo" name="codigo" class="codigo" type="text" inputmode="numeric" pattern="[0-9]{6}"
           autocomplete="one-time-code" required autofocus data-tamanho="6" data-so="algarismos" data-enviar="1">
  </div>
  ${aviso(erro)}${aviso(info, "ok")}
  <button type="submit">Confirmar</button>
</form>
<div class="ligacoes">
  <form method="post" action="/reenviar"><button type="submit" data-ativa-em="${reenviarEm}">Reenviar código</button></form>
  <a href="${CORRIGIR[finalidade]}">Usar outro email</a>
</div>`,
  });
}

// ---------------------------------------------------------------------------
//  A conta
// ---------------------------------------------------------------------------

function ponto(ligado) {
  return `<span class="ponto${ligado ? " ligado" : ""}"><i></i>${ligado ? "Ligado" : "Desligado"}</span>`;
}

function cartaoDoDispositivo(d) {
  const detalhe = d.ligado
    ? `Ligado ${quando(d.desde)}`
    : `Último contacto ${quando(d.visto_em)}`;
  return `
<div class="cartao">
  <div class="cabeca">
    <a class="nome" href="/d/${esc(d.id)}/">${esc(d.nome)}</a>
    ${ponto(d.ligado)}
  </div>
  <p class="detalhe">${detalhe}${d.versao ? ` · versão ${esc(d.versao)}` : ""}</p>
  <details>
    <summary>Mudar o nome ou remover</summary>
    <form method="post" action="/conta/d/${esc(d.id)}/nome">
      <label for="nome-${esc(d.id)}">Nome</label>
      <div class="linha">
        <input id="nome-${esc(d.id)}" name="nome" type="text" maxlength="40" required value="${esc(d.nome)}">
        <button class="pequeno secundario" type="submit">Guardar</button>
      </div>
    </form>
    <form method="post" action="/conta/d/${esc(d.id)}/remover"
          data-confirmar="Remover «${esc(d.nome)}»? O Mostrador apaga a chave e reinicia. Para o voltar a associar, é preciso ativar a ligação remota em casa.">
      <button class="pequeno perigo" type="submit">Remover da conta</button>
    </form>
  </details>
</div>`;
}

const MENSAGENS = {
  adicionado: ["Dispositivo associado.", "ok"],
  removido: ["Dispositivo removido. A chave apaga-se quando ele se ligar.", "ok"],
  nome: ["Nome guardado.", "ok"],
  email: ["O email da conta mudou.", "ok"],
  terminada: ["Sessão terminada.", "ok"],
  terminadas: ["As outras sessões terminaram.", "ok"],
  ecra_expirou: ["A conta está criada, mas o código do ecrã expirou entretanto. Adicione o dispositivo com o código que está agora no ecrã.", "erro"],
  email_ocupado: ["Esse email já pertence a outra conta. O email da conta não mudou.", "erro"],
};

export function paginaConta({ conta, dispositivos, sessoes, sessaoAtual, mensagem = "", erroAdicionar = "", codigoAdicionar = "", nomeAdicionar = "" }) {
  const [texto, tipo] = MENSAGENS[mensagem] || ["", "ok"];
  const linhasDasSessoes = sessoes
    .map((s) => {
      const esta = s.id === sessaoAtual;
      return `<tr>
  <td>${esc(s.aparelho)}${esta ? ' <span class="marca">esta sessão</span>' : ""}</td>
  <td>${esc(quando(s.usada_em))}</td>
  <td>${esta ? "" : `<form method="post" action="/conta/sessoes/${esc(s.id)}/terminar"><button class="pequeno secundario" type="submit">Terminar</button></form>`}</td>
</tr>`;
    })
    .join("");

  return pagina({
    titulo: "A sua conta",
    largo: true,
    centro: false,
    script: true,
    corpo: `
<div class="topo">
  <h1>A sua conta</h1>
  <form method="post" action="/sair"><button class="pequeno secundario" type="submit">Sair</button></form>
</div>
<p class="topo quem">${esc(conta.email)}</p>
${aviso(texto, tipo)}

<h2>Os meus dispositivos</h2>
<div class="cartoes">
${dispositivos.length ? dispositivos.map(cartaoDoDispositivo).join("") : '<p class="vazio">Ainda não tem nenhum dispositivo associado.</p>'}
</div>

<h2>Adicionar um dispositivo</h2>
<form class="painel" method="post" action="/conta/dispositivos">
  <div class="campo">
    <label for="codigo_ecra">Código que aparece no ecrã do Mostrador</label>
    <input id="codigo_ecra" name="codigo_ecra" class="codigo" type="text" required autocomplete="off"
           autocapitalize="characters" spellcheck="false" data-tamanho="6" value="${esc(codigoAdicionar)}">
  </div>
  <div class="campo">
    <label for="nome">Nome (opcional)</label>
    <input id="nome" name="nome" type="text" maxlength="40" placeholder="Casa, Escritório…" value="${esc(nomeAdicionar)}">
  </div>
  ${aviso(erroAdicionar)}
  <button type="submit">Adicionar</button>
</form>

<h2>Sessões</h2>
<div class="painel">
  <table class="sessoes">${linhasDasSessoes}</table>
  ${sessoes.length > 1 ? `<form method="post" action="/conta/sessoes/terminar-outras"><button class="secundario" type="submit">Terminar todas as outras</button></form>` : ""}
</div>

<h2>Email da conta</h2>
<form class="painel" method="post" action="/conta/email">
  <div class="campo">
    <label for="email_novo">Email novo</label>
    <input id="email_novo" name="email" type="email" autocomplete="email" required>
  </div>
  <button class="secundario" type="submit">Mudar email</button>
</form>`,
  });
}

// ---------------------------------------------------------------------------
//  O dispositivo (a página mínima, até haver a página do produto)
// ---------------------------------------------------------------------------

const ROTAS = [
  ["api/estados?formato=texto", "Todos os estados, em texto"],
  ["api/estados", "Todos os estados, em JSON"],
  ["api/logs?formato=texto", "Os logs desta sessão, em texto"],
  ["api/ficheiros?formato=texto", "Os ficheiros da flash, em texto"],
  ["api", "As rotas que se podem usar à distância"],
];

export function paginaDispositivo({ d, estado }) {
  const ligado = estado.ligado;
  return pagina({
    titulo: d.nome,
    largo: true,
    centro: false,
    corpo: `
<div class="topo">
  <h1>${esc(d.nome)}</h1>
  ${ponto(ligado)}
</div>
<p class="sub"><a href="/conta">← A sua conta</a></p>
<div class="painel">
  <dl class="factos">
    <dt>Situação</dt><dd>${ligado ? `Ligado ${esc(quando(estado.desde))}` : "Desligado"}</dd>
    <dt>Último contacto</dt><dd>${ligado ? "agora" : esc(quando(d.visto_em))}</dd>
    <dt>Versão do firmware</dt><dd>${esc(estado.versao || d.versao || "por saber")}</dd>
    <dt>Associado</dt><dd>${esc(quando(d.associado_em))}</dd>
  </dl>
</div>
<h2>Os dados, à distância</h2>
<div class="painel">
  ${ligado ? "" : '<p class="vazio espaco">Com o Mostrador desligado, estas ligações respondem com um erro.</p>'}
  <ul class="rotas">
    ${ROTAS.map(([c, t]) => `<li><a href="${c}">${t}</a><br><code>/d/${esc(d.id)}/${esc(c)}</code></li>`).join("")}
  </ul>
</div>`,
  });
}

export function paginaErro(titulo, texto) {
  return pagina({
    titulo,
    corpo: `<h1>${esc(titulo)}</h1><p class="sub">${esc(texto)}</p><p class="sub"><a href="/">Voltar</a></p>`,
  });
}
