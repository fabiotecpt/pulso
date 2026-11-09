# ============================================================================
#  gerar.py — A letra da hora do ecrã, em VLW, para o firmware
#
#  Desenha os caracteres da hora (0-9, ":" e "-") no Nunito Bold, com
#  anti-aliasing (8 bits de alfa por pixel), e escreve-os no formato VLW que a
#  LovyanGFX carrega da flash (loadFont). Uma letra por modelo de ecrã, no
#  tamanho exato do painel: sem escalar, sem degraus.
#
#  Os algarismos ficam todos com o mesmo avanço (o do mais largo), centrados
#  na sua casa: a hora não salta para os lados quando um algarismo muda.
#
#  Corre-se nesta pasta:  python -I gerar.py
#  Escreve:               reestruturacao/mostrador/letra_da_hora.h
# ============================================================================

import os
import struct
from PIL import Image, ImageDraw, ImageFont

AQUI    = os.path.dirname(os.path.abspath(__file__))
LETRA   = os.path.join(AQUI, 'Nunito[wght].ttf')
DESTINO = os.path.join(AQUI, '..', '..', 'reestruturacao', 'mostrador', 'letra_da_hora.h')

PESO        = 700                 # Bold, no eixo do peso da letra variável
CARACTERES  = '-0123456789:'      # por ordem de código: a LovyanGFX procura por ordem
ALGARISMOS  = '0123456789'
#  A largura de "88:88" em fração do diâmetro do ecrã (a amostra escolhida).
LARGURA_DA_HORA = 0.62

#  A largura de cada painel. As duas letras vão no .h; o ecra.cpp escolhe a
#  do MODELO_DO_ECRA, e o compilador deita fora a outra.
MODELOS = [240, 360]


def abrir(tamanho):
    f = ImageFont.truetype(LETRA, tamanho)
    f.set_variation_by_axes([PESO])
    return f


def avancos(f):
    casa = max(round(f.getlength(c)) for c in ALGARISMOS)
    return {c: (casa if c in ALGARISMOS else round(f.getlength(c))) for c in CARACTERES}, casa


def escolher_tamanho(largura):
    alvo, t = largura * LARGURA_DA_HORA, 8
    while True:
        a, casa = avancos(abrir(t + 1))
        if 4 * casa + a[':'] > alvo:
            return t
        t += 1


def vlw(tamanho):
    f = abrir(tamanho)
    av, _ = avancos(f)
    ascendente, descendente = f.getmetrics()
    cabecalhos, mapas = b'', b''
    for c in CARACTERES:
        x0, y0, x1, y1 = f.getbbox(c, anchor='ls')
        w, h = x1 - x0, y1 - y0
        img = Image.new('L', (w, h), 0)
        ImageDraw.Draw(img).text((-x0, -y0), c, font=f, fill=255, anchor='ls')
        # o algarismo centrado na sua casa
        dx = x0 + (av[c] - round(f.getlength(c))) // 2
        cabecalhos += struct.pack('>7i', ord(c), h, w, av[c], -y0, dx, 0)
        mapas += img.tobytes()
    topo = struct.pack('>6i', len(CARACTERES), 11, tamanho, 0, ascendente, descendente)
    return topo + cabecalhos + mapas


def em_c(nome, dados):
    linhas = []
    for i in range(0, len(dados), 20):
        linhas.append('  ' + ', '.join('0x%02X' % b for b in dados[i:i + 20]) + ',')
    return 'static const uint8_t %s[%d] = {\n%s\n};\n' % (nome, len(dados), '\n'.join(linhas))


partes = []
for largura in MODELOS:
    t = escolher_tamanho(largura)
    dados = vlw(t)
    print('%d: %d px, %d bytes' % (largura, t, len(dados)))
    partes.append('//  O painel de %d: %d px, %d bytes.\n%s' %
                  (largura, t, len(dados), em_c('LETRA_DA_HORA_%d' % largura, dados)))

licenca = open(os.path.join(AQUI, 'OFL.txt'), encoding='utf-8').read().splitlines()[0]
cabeca = """// ============================================================================
//  letra_da_hora.h — A letra da hora do ecrã (Nunito Bold, em VLW)
//
//  GERADO por ferramentas/letra_da_hora/gerar.py: não se edita à mão.
//  Só os caracteres da hora (0-9, ":" e "-"), com anti-aliasing, no tamanho
//  exato de cada painel. Carrega-se com loadFont.
//
//  %s
//  Licença SIL Open Font License 1.1: ferramentas/letra_da_hora/OFL.txt.
//  Esta é uma versão modificada (só alguns caracteres, convertidos).
// ============================================================================

#pragma once

#include <stdint.h>

""" % licenca
io_saida = cabeca + '\n'.join(partes)
with open(DESTINO, 'w', encoding='utf-8', newline='\n') as s:
    s.write(io_saida)
print('escrito', os.path.normpath(DESTINO))
