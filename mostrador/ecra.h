// ============================================================================
//  ecra.h — O contrato da tarefa ecra
//
//  A APRESENTAÇÃO LOCAL, num ecrã redondo por SPI (o GC9B72 de 360×360, o do
//  produto, ou o GC9A01 de 240×240; o MODELO_DO_ECRA do vocabulario.h
//  escolhe). Só lê: não escreve nos dados de ninguém. Falhar não bloqueia
//  nada: o produto fica só sem apresentação local.
//
//  O quadro desenha-se num sprite na PSRAM, e só se envia o que mudou. As
//  partículas que andam à volta são o sinal de vida: paradas, a tarefa
//  encravou; aos soluços, o núcleo está ocupado ou a flash está a gravar.
//
//  Os botões do ecrã também se leem aqui: o esquerdo e o direito passam ao ecrã
//  anterior e ao seguinte.
//
//  Passam cinco ecrãs: o relógio, a potência, o dinheiro por hora, a estimativa
//  do mês e o ambiente. Os de situação entram sobre esta base (documentação do ecra, 19).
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
