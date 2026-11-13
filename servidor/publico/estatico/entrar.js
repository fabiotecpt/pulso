// O campo do código: aceita colar, guarda só o que conta, e envia sozinho
// quando está completo. O botão "Reenviar" acende ao fim do prazo.
"use strict";

for (const campo of document.querySelectorAll("input[data-tamanho]")) {
  const tamanho = Number(campo.dataset.tamanho);
  const so = campo.dataset.so === "algarismos" ? /[^0-9]/g : /[^A-Za-z0-9]/g;
  campo.addEventListener("input", () => {
    const limpo = campo.value.replace(so, "").slice(0, tamanho);
    if (limpo !== campo.value) campo.value = limpo;
    if (campo.dataset.enviar === "1" && limpo.length === tamanho) campo.form.requestSubmit();
  });
}

for (const botao of document.querySelectorAll("button[data-ativa-em]")) {
  const quando = Number(botao.dataset.ativaEm);
  const texto = botao.textContent;
  const passo = () => {
    const faltam = Math.ceil((quando - Date.now()) / 1000);
    if (faltam <= 0) {
      botao.disabled = false;
      botao.textContent = texto;
      return;
    }
    botao.disabled = true;
    botao.textContent = `${texto} (${faltam} s)`;
    setTimeout(passo, 1000);
  };
  passo();
}

for (const formulario of document.querySelectorAll("form[data-confirmar]")) {
  formulario.addEventListener("submit", (e) => {
    if (!confirm(formulario.dataset.confirmar)) e.preventDefault();
  });
}
