// ============================================================================
//  ecra.h — O contrato da tarefa ecra
//
//  A APRESENTAÇÃO LOCAL, num ecrã redondo por SPI (o GC9A01 de 240×240 na
//  bancada, o GC9B72 de 360×360 no produto; o MODELO_DO_ECRA do vocabulario.h
//  escolhe). Só lê: não escreve nos dados de ninguém. Falhar não bloqueia
//  nada: o produto fica só sem apresentação local.
//
//  O quadro inteiro desenha-se num sprite na PSRAM e envia-se de uma vez. As
//  partículas que andam à volta são o sinal de vida: paradas, a tarefa
//  encravou; aos soluços, o núcleo está ocupado ou a flash está a gravar.
//
//  Hoje desenha a hora legal (HH:MM) ao centro. Os ecrãs de dados e os de
//  situação entram sobre esta base (documentação do ecra, 19).
// ============================================================================

#pragma once

#include "comum.h"

#define LISTA_DADOS "ecra_dados.h"
#define ESTADO      EstadoEcra
#include "gerar_estado.h"

//  Inicia o estado, regista a tabela e os tradutores dos logs, e cria a
//  tarefa. Corre no setup().
void ecraIniciar();

//  A fotografia: o estado inteiro, de uma publicação só.
void ecraLer(EstadoEcra& destino);

//  A leitura parcial: a função recebe o estado debaixo da tranca e copia o que
//  lhe interessa, e mais nada.
void ecraConsultar(void (*funcao)(const EstadoEcra& estado, void* contexto), void* contexto);
