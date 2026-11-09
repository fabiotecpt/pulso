// ============================================================================
//  diag_ram.cpp — Contabilidade da RAM interna por chamador (SÓ DE DIAGNÓSTICO)
//
//  Não faz parte do produto. O montar.sh copia o projeto para fora da árvore,
//  junta-lhe este ficheiro, e liga-o com -Wl,--wrap às funções do heap. Assim
//  todas as reservas e libertações, também as das bibliotecas pré-compiladas
//  (Wi-Fi, lwIP, httpd), passam por aqui.
//
//  Para cada bloco que cai na RAM interna: quem o pediu (a pilha de chamadas e
//  a tarefa), e o tamanho. As tabelas vivem na PSRAM. No momento da mínima, tira
//  uma fotografia dos bytes de cada chamador.
//
//  A PROVA DE QUE NADA ESCAPA: total - livre - contabilizado ("resto") fica
//  constante, também na mínima. O resumo mostra-o.
// ============================================================================

#include "rotas.h"
#include <esp_heap_caps.h>
#include <esp_debug_helpers.h>
#include <esp_cpu.h>
#include <esp_memory_utils.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <esp_private/freertos_debug.h>
#include <lwip/stats.h>
#include <stdarg.h>

extern "C" bool spi_flash_cache_enabled(void);

static const uint32_t CAPS_INTERNA = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;

static const uint32_t NUMERO_DE_BLOCOS  = 8192;   // potência de 2
static const uint32_t NUMERO_DE_SITIOS  = 2048;   // potência de 2
static const uint32_t NUMERO_DE_PASSOS  = 512;
static const uint32_t NUMERO_DE_FALHAS  = 256;
static const uint32_t BALDES_DA_LINHA   = 36000;  // 100 ms cada: 1 hora
static const uint8_t  QUADROS           = 8;
static const uint32_t FOLGA_DA_FOTOGRAFIA = 256;

struct Bloco {
  uint32_t ponteiro;  // 0: livre
  uint32_t tamanho;
  uint32_t sitio;
};

struct Sitio {
  uint32_t quadros[QUADROS];  // 0: livre
  char     tarefa[8];
  uint32_t atuais;
  uint32_t blocos;
  uint32_t pico;
  uint32_t reservas;
  uint32_t totalKb;
  uint32_t resto;
  uint32_t maiorPedido;
  uint32_t falhas;
  uint32_t aPsram;     // pedidos < limiar que caíram na PSRAM, por a interna não dar
  uint32_t noMinimo;
  uint32_t naBase;
};

struct Passo {
  uint32_t ms;
  uint32_t livre;
  uint32_t maiorBloco;
  uint32_t pedido;
  uint32_t sitio;
};

struct Falha {
  uint32_t ms;
  uint32_t pedido;
  uint32_t caps;
  uint32_t livre;
  uint32_t maiorBloco;
  uint32_t sitio;
};

static Bloco*    blocos  = nullptr;
static Sitio*    sitios  = nullptr;
static Passo*    passos  = nullptr;
static Falha*    falhas  = nullptr;
static uint32_t* linha   = nullptr;

static portMUX_TYPE tranca = portMUX_INITIALIZER_UNLOCKED;
static volatile bool ativo = false;

static uint32_t sitiosUsados = 0, blocosVivos = 0, bytesVivos = 0;
static uint32_t minimo = UINT32_MAX, ultimaFotografia = UINT32_MAX;
static uint32_t maiorBlocoNoMinimo = 0, tarefasNoMinimo = 0;
static uint32_t msDoMinimo = 0, vivosNoMinimo = 0, bytesNoMinimo = 0, pedidoDoMinimo = 0, sitioDoMinimo = 0;
static uint32_t numeroDePassos = 0, numeroDeFalhas = 0;
static uint32_t falhasDoCallback = 0, ultimaFalhaDoCallbackTam = 0, ultimaFalhaDoCallbackCaps = 0;
static uint32_t saltadasEmIsr = 0, tabelaCheia = 0, sitiosCheios = 0;
static uint32_t msDoZero = 0;
#ifndef DIAG_LIMIAR_ARRANQUE
#define DIAG_LIMIAR_ARRANQUE 4096
#endif
static uint32_t limiarAtual = DIAG_LIMIAR_ARRANQUE;
static uint32_t minimoDma = UINT32_MAX, maiorDmaNoMinimo = 0;

extern "C" {
void* __real_heap_caps_malloc(size_t, uint32_t);
void* __real_heap_caps_calloc(size_t, size_t, uint32_t);
void* __real_heap_caps_realloc(void*, size_t, uint32_t);
void  __real_heap_caps_free(void*);
void* __real_heap_caps_malloc_default(size_t);
void* __real_heap_caps_realloc_default(void*, size_t);
void* __real_heap_caps_aligned_alloc(size_t, size_t, uint32_t);
void* __real_heap_caps_aligned_alloc_default(size_t, size_t);
void* __real_heap_caps_aligned_calloc(size_t, size_t, size_t, uint32_t);
void* __real_heap_caps_malloc_prefer(size_t, size_t, ...);
void* __real_heap_caps_calloc_prefer(size_t, size_t, size_t, ...);
void* __real_heap_caps_realloc_prefer(void*, size_t, size_t, ...);
}

static inline uint32_t IRAM_ATTR hash32(uint32_t x) {
  x ^= x >> 15;
  x *= 0x2c1b3c6dU;
  x ^= x >> 12;
  return x;
}

static inline bool IRAM_ATTR podeContar() {
  if (!ativo) return false;
  if (xPortInIsrContext() || !spi_flash_cache_enabled()) {
    saltadasEmIsr++;
    return false;
  }
  return true;
}

//  A pilha de chamadas, sem o próprio diag.
static void IRAM_ATTR capturar(uint32_t* quadros) {
  esp_backtrace_frame_t f = {};
  esp_backtrace_get_start(&f.pc, &f.sp, &f.next_pc);
  for (uint8_t i = 0; i < QUADROS; i++) quadros[i] = 0;
  uint8_t n = 0;
  uint8_t salto = 2;  // capturar() e o invólucro __wrap_
  while (n < QUADROS && f.next_pc != 0) {
    if (!esp_backtrace_get_next_frame(&f)) break;
    if (salto > 0) {
      salto--;
      continue;
    }
    //  Os dois bits de cima são o tamanho da janela; o -3 aponta para a chamada.
    uint32_t pc = f.pc;
    if (pc & 0x80000000u) pc = (pc & 0x3fffffffu) | 0x40000000u;
    quadros[n++] = pc - 3;
  }
  if (quadros[0] == 0) quadros[0] = 1;
}

//  Dentro da tranca.
static uint32_t IRAM_ATTR sitioDe(const uint32_t* quadros, const char* tarefa) {
  uint32_t h = 0;
  for (uint8_t i = 0; i < QUADROS; i++) h = hash32(h ^ quadros[i]);
  for (uint8_t i = 0; i < 8 && tarefa[i] != 0; i++) h = hash32(h ^ (uint8_t)tarefa[i]);
  uint32_t i = h & (NUMERO_DE_SITIOS - 1);
  //  O sítio 0 fica para os que não couberem.
  for (uint32_t tentativas = 0; tentativas < NUMERO_DE_SITIOS; tentativas++) {
    if (i == 0) i = 1;
    Sitio& s = sitios[i];
    if (s.quadros[0] == 0) {
      if (sitiosUsados >= NUMERO_DE_SITIOS - 16) {
        sitiosCheios++;
        return 0;
      }
      for (uint8_t q = 0; q < QUADROS; q++) s.quadros[q] = quadros[q];
      for (uint8_t q = 0; q < 8; q++) {
        s.tarefa[q] = tarefa[q];
        if (tarefa[q] == 0) break;
      }
      sitiosUsados++;
      return i;
    }
    bool igual = true;
    for (uint8_t q = 0; q < QUADROS && igual; q++) igual = s.quadros[q] == quadros[q];
    if (igual) {
      for (uint8_t q = 0; q < 8 && igual; q++) {
        igual = s.tarefa[q] == tarefa[q];
        if (tarefa[q] == 0) break;
      }
    }
    if (igual) return i;
    i = (i + 1) & (NUMERO_DE_SITIOS - 1);
  }
  sitiosCheios++;
  return 0;
}

//  Dentro da tranca. Sonda linear, com a remoção por recuo.
static void IRAM_ATTR blocoInserir(uint32_t ponteiro, uint32_t tamanho, uint32_t sitio) {
  if (blocosVivos >= NUMERO_DE_BLOCOS - 64) {
    tabelaCheia++;
    return;
  }
  uint32_t i = hash32(ponteiro) & (NUMERO_DE_BLOCOS - 1);
  while (blocos[i].ponteiro != 0) i = (i + 1) & (NUMERO_DE_BLOCOS - 1);
  blocos[i].ponteiro = ponteiro;
  blocos[i].tamanho  = tamanho;
  blocos[i].sitio    = sitio;
  blocosVivos++;
  bytesVivos += tamanho;
  Sitio& s = sitios[sitio];
  s.atuais += tamanho;
  s.blocos++;
  if (s.atuais > s.pico) s.pico = s.atuais;
}

static bool IRAM_ATTR blocoRemover(uint32_t ponteiro) {
  uint32_t i = hash32(ponteiro) & (NUMERO_DE_BLOCOS - 1);
  while (blocos[i].ponteiro != ponteiro) {
    if (blocos[i].ponteiro == 0) return false;
    i = (i + 1) & (NUMERO_DE_BLOCOS - 1);
  }
  const uint32_t tamanho = blocos[i].tamanho;
  Sitio&         s       = sitios[blocos[i].sitio];
  s.atuais -= tamanho;
  s.blocos--;
  blocosVivos--;
  bytesVivos -= tamanho;
  uint32_t j = i;
  for (;;) {
    blocos[i].ponteiro = 0;
    for (;;) {
      j = (j + 1) & (NUMERO_DE_BLOCOS - 1);
      if (blocos[j].ponteiro == 0) return true;
      const uint32_t k = hash32(blocos[j].ponteiro) & (NUMERO_DE_BLOCOS - 1);
      if ((i <= j) ? (i < k && k <= j) : (i < k || k <= j)) continue;
      break;
    }
    blocos[i] = blocos[j];
    i         = j;
  }
}

static void IRAM_ATTR tirarFotografia() {
  for (uint32_t i = 0; i < NUMERO_DE_SITIOS; i++) {
    if (sitios[i].quadros[0] != 0) sitios[i].noMinimo = sitios[i].atuais;
  }
}

//  Depois de uma reserva que caiu na interna.
static void IRAM_ATTR registarReserva(void* p, size_t pedido) {
  uint32_t quadros[QUADROS];
  capturar(quadros);
  char tarefa[8] = {0};
  const char* nome = pcTaskGetName(nullptr);
  if (nome != nullptr) {
    for (uint8_t i = 0; i < 8 && nome[i] != 0; i++) tarefa[i] = nome[i];
  }
  const uint32_t tamanho = (uint32_t)heap_caps_get_allocated_size(p);
  const uint32_t livre   = (uint32_t)heap_caps_get_free_size(CAPS_INTERNA);
  const uint32_t agoraMs = (uint32_t)(esp_timer_get_time() / 1000);
  const uint32_t livreDma = (uint32_t)heap_caps_get_free_size(MALLOC_CAP_DMA);

  bool novoMinimo = false;
  portENTER_CRITICAL(&tranca);
  const uint32_t sitio = sitioDe(quadros, tarefa);
  blocoInserir((uint32_t)p, tamanho, sitio);
  Sitio& s = sitios[sitio];
  s.reservas++;
  s.resto += tamanho;
  if (s.resto >= 1024) {
    s.totalKb += s.resto / 1024;
    s.resto %= 1024;
  }
  if (pedido > s.maiorPedido) s.maiorPedido = pedido;

  const uint32_t balde = (agoraMs - msDoZero) / 100;
  if (balde < BALDES_DA_LINHA && (linha[balde] == 0 || livre < linha[balde])) linha[balde] = livre;

  if (livreDma < minimoDma) minimoDma = livreDma;
  if (livre < minimo) {
    minimo          = livre;
    msDoMinimo      = agoraMs;
    vivosNoMinimo   = blocosVivos;
    bytesNoMinimo   = bytesVivos;
    pedidoDoMinimo  = pedido;
    sitioDoMinimo   = sitio;
    if (livre + FOLGA_DA_FOTOGRAFIA <= ultimaFotografia) {
      tirarFotografia();
      ultimaFotografia = livre;
      novoMinimo       = true;
    }
  }
  portEXIT_CRITICAL(&tranca);

  if (novoMinimo) {
    //  Percorre o heap: fora da tranca, e só de passo em passo.
    const uint32_t maior = (uint32_t)heap_caps_get_largest_free_block(CAPS_INTERNA);
    maiorDmaNoMinimo = (uint32_t)heap_caps_get_largest_free_block(MALLOC_CAP_DMA);
    const uint32_t tarefas = (uint32_t)uxTaskGetNumberOfTasks();
    portENTER_CRITICAL(&tranca);
    maiorBlocoNoMinimo = maior;
    tarefasNoMinimo    = tarefas;
    if (numeroDePassos < NUMERO_DE_PASSOS) {
      Passo& passo     = passos[numeroDePassos++];
      passo.ms         = agoraMs;
      passo.livre      = livre;
      passo.maiorBloco = maior;
      passo.pedido     = pedido;
      passo.sitio      = sitio;
    }
    portEXIT_CRITICAL(&tranca);
  }
}

//  Um pedido que ficou sem memória, ou que queria a interna e foi para a PSRAM.
static void IRAM_ATTR registarSemInterna(size_t pedido, uint32_t caps, bool falhou) {
  uint32_t quadros[QUADROS];
  capturar(quadros);
  char tarefa[8] = {0};
  const char* nome = pcTaskGetName(nullptr);
  if (nome != nullptr) {
    for (uint8_t i = 0; i < 8 && nome[i] != 0; i++) tarefa[i] = nome[i];
  }
  const uint32_t livre   = (uint32_t)heap_caps_get_free_size(CAPS_INTERNA);
  const uint32_t agoraMs = (uint32_t)(esp_timer_get_time() / 1000);
  //  O maior bloco que serviria a quem falhou: nas capacidades pedidas.
  const uint32_t maior   = falhou ? (uint32_t)heap_caps_get_largest_free_block(caps != 0 ? caps : CAPS_INTERNA) : 0;
  const uint32_t livreDaCapacidade = falhou ? (uint32_t)heap_caps_get_free_size(caps != 0 ? caps : CAPS_INTERNA) : 0;
  portENTER_CRITICAL(&tranca);
  const uint32_t sitio = sitioDe(quadros, tarefa);
  if (falhou) {
    sitios[sitio].falhas++;
    if (numeroDeFalhas < NUMERO_DE_FALHAS) {
      Falha& f     = falhas[numeroDeFalhas];
      f.ms         = agoraMs;
      f.pedido     = pedido;
      f.caps       = caps;
      f.livre      = livreDaCapacidade;
      f.maiorBloco = maior;
      f.sitio      = sitio;
    }
    numeroDeFalhas++;
  } else {
    sitios[sitio].aPsram++;
  }
  portEXIT_CRITICAL(&tranca);
}

static void IRAM_ATTR registarLibertacao(void* p) {
  if (!podeContar() || p == nullptr || !esp_ptr_internal(p)) return;
  portENTER_CRITICAL(&tranca);
  blocoRemover((uint32_t)p);
  portEXIT_CRITICAL(&tranca);
}

//  Depois de qualquer reserva. "semInternaPossivel": o pedido podia ir à
//  interna, e por isso, se foi à PSRAM, foi por a interna não dar.
static inline void IRAM_ATTR apos(void* r, size_t pedido, uint32_t caps, bool semInternaPossivel) {
  if (pedido == 0 || !podeContar()) return;
  if (r == nullptr) registarSemInterna(pedido, caps, true);
  else if (esp_ptr_internal(r)) registarReserva(r, pedido);
  else if (semInternaPossivel) registarSemInterna(pedido, caps, false);
}

extern "C" {

void* IRAM_ATTR __wrap_heap_caps_malloc(size_t n, uint32_t caps) {
  void* r = __real_heap_caps_malloc(n, caps);
  apos(r, n, caps, false);
  return r;
}

void* IRAM_ATTR __wrap_heap_caps_calloc(size_t a, size_t b, uint32_t caps) {
  void* r = __real_heap_caps_calloc(a, b, caps);
  apos(r, a * b, caps, false);
  return r;
}

void* IRAM_ATTR __wrap_heap_caps_malloc_default(size_t n) {
  void* r = __real_heap_caps_malloc_default(n);
  apos(r, n, 0, n < limiarAtual);
  return r;
}

void* IRAM_ATTR __wrap_heap_caps_realloc(void* p, size_t n, uint32_t caps) {
  registarLibertacao(p);
  void* r = __real_heap_caps_realloc(p, n, caps);
  if (r == nullptr && n != 0 && p != nullptr && podeContar() && esp_ptr_internal(p)) registarReserva(p, n);
  apos(r, n, caps, false);
  return r;
}

void* IRAM_ATTR __wrap_heap_caps_realloc_default(void* p, size_t n) {
  registarLibertacao(p);
  void* r = __real_heap_caps_realloc_default(p, n);
  if (r == nullptr && n != 0 && p != nullptr && podeContar() && esp_ptr_internal(p)) registarReserva(p, n);
  apos(r, n, 0, n < limiarAtual);
  return r;
}

void IRAM_ATTR __wrap_heap_caps_free(void* p) {
  registarLibertacao(p);
  __real_heap_caps_free(p);
}

void* IRAM_ATTR __wrap_heap_caps_aligned_alloc(size_t al, size_t n, uint32_t caps) {
  void* r = __real_heap_caps_aligned_alloc(al, n, caps);
  apos(r, n, caps, false);
  return r;
}

void* IRAM_ATTR __wrap_heap_caps_aligned_alloc_default(size_t al, size_t n) {
  void* r = __real_heap_caps_aligned_alloc_default(al, n);
  apos(r, n, 0, false);
  return r;
}

void* IRAM_ATTR __wrap_heap_caps_aligned_calloc(size_t al, size_t a, size_t b, uint32_t caps) {
  void* r = __real_heap_caps_aligned_calloc(al, a, b, caps);
  apos(r, a * b, caps, false);
  return r;
}

//  Os variádicos: reencaminham-se até quatro capacidades (o máximo que o core usa).
void* IRAM_ATTR __wrap_heap_caps_malloc_prefer(size_t n, size_t num, ...) {
  va_list v;
  va_start(v, num);
  uint32_t c[4] = {0, 0, 0, 0};
  for (size_t i = 0; i < num && i < 4; i++) c[i] = va_arg(v, uint32_t);
  va_end(v);
  void* r = __real_heap_caps_malloc_prefer(n, num, c[0], c[1], c[2], c[3]);
  apos(r, n, c[0], false);
  return r;
}

void* IRAM_ATTR __wrap_heap_caps_calloc_prefer(size_t a, size_t b, size_t num, ...) {
  va_list v;
  va_start(v, num);
  uint32_t c[4] = {0, 0, 0, 0};
  for (size_t i = 0; i < num && i < 4; i++) c[i] = va_arg(v, uint32_t);
  va_end(v);
  void* r = __real_heap_caps_calloc_prefer(a, b, num, c[0], c[1], c[2], c[3]);
  apos(r, a * b, c[0], false);
  return r;
}

void* IRAM_ATTR __wrap_heap_caps_realloc_prefer(void* p, size_t n, size_t num, ...) {
  va_list v;
  va_start(v, num);
  uint32_t c[4] = {0, 0, 0, 0};
  for (size_t i = 0; i < num && i < 4; i++) c[i] = va_arg(v, uint32_t);
  va_end(v);
  registarLibertacao(p);
  void* r = __real_heap_caps_realloc_prefer(p, n, num, c[0], c[1], c[2], c[3]);
  if (r == nullptr && n != 0 && p != nullptr && podeContar() && esp_ptr_internal(p)) registarReserva(p, n);
  apos(r, n, c[0], false);
  return r;
}

}  // extern "C"

static void IRAM_ATTR aoFalhar(size_t tamanho, uint32_t caps, const char*) {
  falhasDoCallback++;
  ultimaFalhaDoCallbackTam  = tamanho;
  ultimaFalhaDoCallbackCaps = caps;
}

// --- os envios do túnel (o montar.sh liga-os com a variável ENVIOS) ---
struct AnomaliaDeEnvio { uint32_t ms; int32_t n; uint32_t pedido; uint32_t esperaMs; int32_t numero; };
static const uint32_t NUMERO_DE_ANOMALIAS = 64;
static AnomaliaDeEnvio anomalias[NUMERO_DE_ANOMALIAS];
static uint32_t enviosInteiros = 0, enviosCurtos = 0, enviosZero = 0, enviosNegativos = 0, numeroDeAnomalias = 0, esperaMaximaMs = 0;
void diagRegistarEnvio(int n, size_t pedido, uint32_t esperaMs, int numero) {
  if (esperaMs > esperaMaximaMs) esperaMaximaMs = esperaMs;
  if (n == (int)pedido) { enviosInteiros++; return; }
  if (n < 0) enviosNegativos++;
  else if (n == 0) enviosZero++;
  else enviosCurtos++;
  AnomaliaDeEnvio& a = anomalias[numeroDeAnomalias++ % NUMERO_DE_ANOMALIAS];
  a.ms = (uint32_t)(esp_timer_get_time() / 1000);
  a.n = n; a.pedido = pedido; a.esperaMs = esperaMs; a.numero = numero;
}

// --- a rota ------------------------------------------------------------------

//  Declarada pelo montar.sh dentro da ota.cpp da cópia.
void diagPedirVerificacaoDaOta();

static void diagZerar() {
  portENTER_CRITICAL(&tranca);
  minimo = UINT32_MAX;
  minimoDma = UINT32_MAX;
  ultimaFotografia = UINT32_MAX;
  numeroDePassos = 0;
  numeroDeFalhas = 0;
  falhasDoCallback = 0;
  msDoZero = (uint32_t)(esp_timer_get_time() / 1000);
  for (uint32_t i = 0; i < NUMERO_DE_SITIOS; i++) {
    Sitio& s = sitios[i];
    if (s.quadros[0] == 0) continue;
    s.naBase = s.atuais;
    s.noMinimo = s.atuais;
    s.pico = s.atuais;
    s.reservas = 0;
    s.totalKb = 0;
    s.resto = 0;
    s.maiorPedido = 0;
    s.falhas = 0;
    s.aPsram = 0;
  }
  portEXIT_CRITICAL(&tranca);
  for (uint32_t i = 0; i < BALDES_DA_LINHA; i++) linha[i] = 0;
}

static void diagRota(const PedidoDaRota& pedido, RespostaDaRota& resposta) {
  const char* acao = pedido.parametro("acao");
  if (acao == nullptr) acao = "resumo";
  resposta.comecar(200, "text/plain", -1, nullptr);
  TextoDaRota t(resposta);

  if (strcmp(acao, "zero") == 0) {
    diagZerar();
    t.print("ok\n");
  } else if (strcmp(acao, "limiar") == 0) {
    const char* n = pedido.parametro("n");
    limiarAtual = (n != nullptr) ? (uint32_t)atoi(n) : 4096;
    heap_caps_malloc_extmem_enable(limiarAtual);
    t.printf("limiar %lu\n", (unsigned long)limiarAtual);
  } else if (strcmp(acao, "ota") == 0) {
    diagPedirVerificacaoDaOta();
    t.print("pedida\n");
  } else if (strcmp(acao, "resumo") == 0) {
    const uint32_t total = heap_caps_get_total_size(CAPS_INTERNA);
    const uint32_t livre = heap_caps_get_free_size(CAPS_INTERNA);
    t.printf("total %lu\nlivre %lu\nmaiorBloco %lu\nminimaExata %lu\n", (unsigned long)total, (unsigned long)livre,
             (unsigned long)heap_caps_get_largest_free_block(CAPS_INTERNA),
             (unsigned long)heap_caps_get_minimum_free_size(CAPS_INTERNA));
    t.printf("dmaLivre %lu\ndmaMaiorBloco %lu\ndmaMinimoDesdeZero %lu\ndmaMaiorNoMinimo %lu\ndmaTotal %lu\n",
             (unsigned long)heap_caps_get_free_size(MALLOC_CAP_DMA),
             (unsigned long)heap_caps_get_largest_free_block(MALLOC_CAP_DMA), (unsigned long)minimoDma,
             (unsigned long)maiorDmaNoMinimo, (unsigned long)heap_caps_get_total_size(MALLOC_CAP_DMA));
    t.printf("rtcLivre %lu\nrtcTotal %lu\n", (unsigned long)heap_caps_get_free_size(MALLOC_CAP_RTCRAM),
             (unsigned long)heap_caps_get_total_size(MALLOC_CAP_RTCRAM));
    t.printf("psramLivre %lu\npsramMinima %lu\n", (unsigned long)heap_caps_get_free_size(MALLOC_CAP_SPIRAM),
             (unsigned long)heap_caps_get_minimum_free_size(MALLOC_CAP_SPIRAM));
    t.printf("contabilizado %lu\nblocos %lu\nresto %ld\n", (unsigned long)bytesVivos, (unsigned long)blocosVivos,
             (long)(total - livre - bytesVivos));
    t.printf("minimoDesdeZero %lu\nmsDoMinimo %lu\nmsDesdeZero %lu\n", (unsigned long)minimo,
             (unsigned long)(msDoMinimo - msDoZero), (unsigned long)((uint32_t)(esp_timer_get_time() / 1000) - msDoZero));
    t.printf("maiorBlocoNoMinimo %lu\ntarefasNoMinimo %lu\ntarefasAgora %lu\n", (unsigned long)maiorBlocoNoMinimo,
             (unsigned long)tarefasNoMinimo, (unsigned long)uxTaskGetNumberOfTasks());
    t.printf("contabilizadoNoMinimo %lu\nblocosNoMinimo %lu\nrestoNoMinimo %ld\n", (unsigned long)bytesNoMinimo,
             (unsigned long)vivosNoMinimo, (long)(total - minimo - bytesNoMinimo));
    t.printf("pedidoDoMinimo %lu\nsitioDoMinimo %lu\n", (unsigned long)pedidoDoMinimo, (unsigned long)sitioDoMinimo);
    t.printf("falhas %lu\nfalhasDoCallback %lu\nultimaFalhaDoCallback %lu caps 0x%lx\n", (unsigned long)numeroDeFalhas,
             (unsigned long)falhasDoCallback, (unsigned long)ultimaFalhaDoCallbackTam,
             (unsigned long)ultimaFalhaDoCallbackCaps);
    t.printf("saltadasEmIsr %lu\ntabelaCheia %lu\nsitiosCheios %lu\nsitiosUsados %lu\nlimiar %lu\n",
             (unsigned long)saltadasEmIsr, (unsigned long)tabelaCheia, (unsigned long)sitiosCheios,
             (unsigned long)sitiosUsados, (unsigned long)limiarAtual);
    t.printf("pilhaDaTarefa %lu\n", (unsigned long)uxTaskGetStackHighWaterMark(nullptr));
  } else if (strcmp(acao, "sitios") == 0) {
    t.print("sitio,tarefa,atuais,blocos,pico,noMinimo,naBase,reservas,totalKb,maiorPedido,falhas,aPsram,f0,f1,f2,f3,f4,f5,f6,f7\n");
    for (uint32_t i = 0; i < NUMERO_DE_SITIOS; i++) {
      const Sitio& s = sitios[i];
      if (s.quadros[0] == 0) continue;
      char nome[9] = {0};
      memcpy(nome, s.tarefa, 8);
      char l[220];
      const int n = snprintf(l, sizeof(l),
                             "%lu,%s,%lu,%lu,%lu,%lu,%lu,%lu,%lu,%lu,%lu,%lu,%08lx,%08lx,%08lx,%08lx,%08lx,%08lx,%08lx,%08lx\n",
                             (unsigned long)i, nome, (unsigned long)s.atuais, (unsigned long)s.blocos,
                             (unsigned long)s.pico, (unsigned long)s.noMinimo, (unsigned long)s.naBase,
                             (unsigned long)s.reservas, (unsigned long)s.totalKb, (unsigned long)s.maiorPedido,
                             (unsigned long)s.falhas, (unsigned long)s.aPsram, (unsigned long)s.quadros[0],
                             (unsigned long)s.quadros[1], (unsigned long)s.quadros[2], (unsigned long)s.quadros[3],
                             (unsigned long)s.quadros[4], (unsigned long)s.quadros[5], (unsigned long)s.quadros[6],
                             (unsigned long)s.quadros[7]);
      resposta.escrever(l, (size_t)n);
    }
  } else if (strcmp(acao, "passos") == 0) {
    t.print("ms,livre,maiorBloco,pedido,sitio\n");
    for (uint32_t i = 0; i < numeroDePassos; i++) {
      const Passo& p = passos[i];
      t.printf("%lu,%lu,%lu,%lu,%lu\n", (unsigned long)(p.ms - msDoZero), (unsigned long)p.livre,
               (unsigned long)p.maiorBloco, (unsigned long)p.pedido, (unsigned long)p.sitio);
    }
  } else if (strcmp(acao, "falhas") == 0) {
    t.print("ms,pedido,caps,livre,maiorBloco,sitio\n");
    for (uint32_t i = 0; i < numeroDeFalhas && i < NUMERO_DE_FALHAS; i++) {
      const Falha& f = falhas[i];
      t.printf("%lu,%lu,0x%lx,%lu,%lu,%lu\n", (unsigned long)(f.ms - msDoZero), (unsigned long)f.pedido,
               (unsigned long)f.caps, (unsigned long)f.livre, (unsigned long)f.maiorBloco, (unsigned long)f.sitio);
    }
  } else if (strcmp(acao, "linha") == 0) {
    //  Só os baldes de 100 ms com reservas: balde,livre.
    for (uint32_t i = 0; i < BALDES_DA_LINHA; i++) {
      if (linha[i] != 0) t.printf("%lu,%lu\n", (unsigned long)i, (unsigned long)linha[i]);
    }
  } else if (strcmp(acao, "lwip") == 0) {
#if LWIP_STATS
    t.printf("tcp recv %lu xmit %lu drop %lu err %lu memerr %lu rterr %lu\n", (unsigned long)lwip_stats.tcp.recv,
             (unsigned long)lwip_stats.tcp.xmit, (unsigned long)lwip_stats.tcp.drop, (unsigned long)lwip_stats.tcp.err,
             (unsigned long)lwip_stats.tcp.memerr, (unsigned long)lwip_stats.tcp.rterr);
#else
    t.print("LWIP_STATS desligado\n");
#endif
  } else if (strcmp(acao, "envios") == 0) {
    t.printf("inteiros %lu curtos %lu zero %lu negativos %lu esperaMaximaMs %lu\n", (unsigned long)enviosInteiros, (unsigned long)enviosCurtos,
             (unsigned long)enviosZero, (unsigned long)enviosNegativos, (unsigned long)esperaMaximaMs);
    const uint32_t q = numeroDeAnomalias < NUMERO_DE_ANOMALIAS ? numeroDeAnomalias : NUMERO_DE_ANOMALIAS;
    for (uint32_t i = 0; i < q; i++) t.printf("%lu ms: n=%ld de %lu, espera %lu ms, errno %ld\n", (unsigned long)anomalias[i].ms, (long)anomalias[i].n,
             (unsigned long)anomalias[i].pedido, (unsigned long)anomalias[i].esperaMs, (long)anomalias[i].numero);
  } else if (strcmp(acao, "pilhas") == 0) {
    //  Onde está cada tarefa parada. Num Xtensa, o topo da pilha de uma tarefa
    //  fora de execução é a moldura: {exit, pc, ps, next, a0, a1} se ela cedeu
    //  (exit 0), {exit, pc, ps, a0, a1} se foi interrompida.
    const UBaseType_t n = uxTaskGetNumberOfTasks();
    TaskStatus_t* lista =
        (TaskStatus_t*)__real_heap_caps_malloc(sizeof(TaskStatus_t) * (n + 4), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (lista != nullptr) {
      const UBaseType_t m = uxTaskGetSystemState(lista, n + 4, nullptr);
      for (UBaseType_t i = 0; i < m; i++) {
        if (lista[i].xHandle == xTaskGetCurrentTaskHandle()) continue;
        TaskSnapshot_t foto = {};
        if (vTaskGetSnapshot(lista[i].xHandle, &foto) != pdTRUE) continue;
        const uint32_t* moldura = (const uint32_t*)foto.pxTopOfStack;
        esp_backtrace_frame_t f = {};
        if (moldura[0] == 0) {
          f.pc = moldura[1];
          f.next_pc = moldura[4];
          f.sp = moldura[5];
        } else {
          f.pc = moldura[1];
          f.next_pc = moldura[3];
          f.sp = moldura[4];
        }
        t.printf("%s,%d", lista[i].pcTaskName, (int)lista[i].eCurrentState);
        for (uint8_t q = 0; q < 14; q++) {
          uint32_t pc = f.pc;
          if (pc & 0x80000000u) pc = (pc & 0x3fffffffu) | 0x40000000u;
          t.printf(",%08lx", (unsigned long)pc);
          if (f.next_pc == 0 || !esp_ptr_executable((void*)((f.next_pc & 0x3fffffffu) | 0x40000000u))) break;
          if (!esp_backtrace_get_next_frame(&f)) break;
        }
        t.print("\n");
      }
      __real_heap_caps_free(lista);
    }
  } else if (strcmp(acao, "tarefas") == 0) {
    const UBaseType_t n = uxTaskGetNumberOfTasks();
    TaskStatus_t* lista =
        (TaskStatus_t*)__real_heap_caps_malloc(sizeof(TaskStatus_t) * (n + 4), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (lista != nullptr) {
      const UBaseType_t m = uxTaskGetSystemState(lista, n + 4, nullptr);
      t.print("tarefa,prioridade,pilhaMinimaLivre\n");
      for (UBaseType_t i = 0; i < m; i++) {
        t.printf("%s,%u,%lu\n", lista[i].pcTaskName, (unsigned)lista[i].uxCurrentPriority,
                 (unsigned long)lista[i].usStackHighWaterMark);
      }
      __real_heap_caps_free(lista);
    }
  } else {
    t.print("acao: resumo|sitios|passos|falhas|linha|zero|limiar&n=|ota|tarefas|lwip\n");
  }
}

void diagIniciar() {
  const uint32_t psram = MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT;
  blocos = (Bloco*)__real_heap_caps_calloc(NUMERO_DE_BLOCOS, sizeof(Bloco), psram);
  sitios = (Sitio*)__real_heap_caps_calloc(NUMERO_DE_SITIOS, sizeof(Sitio), psram);
  passos = (Passo*)__real_heap_caps_calloc(NUMERO_DE_PASSOS, sizeof(Passo), psram);
  falhas = (Falha*)__real_heap_caps_calloc(NUMERO_DE_FALHAS, sizeof(Falha), psram);
  linha  = (uint32_t*)__real_heap_caps_calloc(BALDES_DA_LINHA, sizeof(uint32_t), psram);
  if (blocos == nullptr || sitios == nullptr || passos == nullptr || falhas == nullptr || linha == nullptr) return;
  sitios[0].quadros[0] = 1;  // os que não couberem
  memcpy(sitios[0].tarefa, "cheio", 6);
  msDoZero = (uint32_t)(esp_timer_get_time() / 1000);
  heap_caps_register_failed_alloc_callback(aoFalhar);
  if (limiarAtual != 4096) heap_caps_malloc_extmem_enable(limiarAtual);
  ativo = true;
  rotasRegistar("/api/diag", METODO_DA_ROTA_GET | METODO_DA_ROTA_POST, ORIGEM_LOCAL, false, diagRota,
                "Diagnóstico da RAM interna");
}
