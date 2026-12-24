# ============================================================================
#  gerar.py — As letras do ecrã, em VLW, para o firmware
#
#  Desenha os caracteres no Nunito Bold, com anti-aliasing (8 bits de alfa por
#  pixel), e escreve-os no formato VLW, que o ecra.cpp lê da flash onde está.
#  Quatro letras por modelo de ecrã (os algarismos grandes, o texto, a unidade e o
#  ambiente, com os ícones dele), no tamanho exato do painel: sem escalar, sem degraus.
#
#  Os algarismos ficam todos com o mesmo avanço (o do mais largo), centrados
#  na sua casa: a hora não salta para os lados quando um algarismo muda.
#
#  Corre-se nesta pasta:  python -I gerar.py
#  Escreve:               mostrador/letra_da_hora.h
# ============================================================================

import math
import os
import struct
from PIL import Image, ImageDraw, ImageFont

AQUI    = os.path.dirname(os.path.abspath(__file__))
LETRA   = os.path.join(AQUI, 'Nunito[wght].ttf')
DESTINO = os.path.join(AQUI, '..', '..', 'mostrador', 'letra_da_hora.h')

PESO        = 700                 # Bold, no eixo do peso da letra variável
CARACTERES  = ',-0123456789:<'    # os dos algarismos grandes
ALGARISMOS  = '0123456789'
#  A largura de "88:88" em fração do diâmetro do ecrã (a amostra escolhida).
LARGURA_DA_HORA = 0.62

#  As letras pequenas: o nome, o tamanho em fração do diâmetro do ecrã e os
#  caracteres. O texto leva o alfabeto todo, para um texto novo no ecrã não
#  pedir uma letra nova.
PEQUENAS = [
    ('LETRA_DO_TEXTO',   1 / 15,   ' -/0123456789'
                                   'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz'
                                   '%°ÀÁÂÃÇÉÊÍÓÔÕÚàáâãçéêíóôõú€'),
    ('LETRA_DA_UNIDADE', 7 / 90,   'Wk'),
    ('LETRA_DO_AMBIENTE', 58 / 360, '\x02\x03,-0123456789'),
]

#  Os ícones são caracteres da letra do ambiente, desenhados aqui com as medidas
#  de uma letra de 58 px e reduzidos com anti-aliasing: o termómetro (2) e a
#  gota (3), com o reflexo em baixo à esquerda. Assim desvanecem com o texto.
MEDIDA_DOS_ICONES = 58
FINURA            = 16


def icone(c, tamanho):
    """A imagem, o avanço, e a altura do topo sobre a linha de base."""
    e = FINURA
    if c == '\x03':
        w, h, acima, folga = 30, 47, 44, 11
    else:
        w, h, acima, folga = 22, 48, 43, 13
    grande = Image.new('L', (w * e, h * e), 0)
    d = ImageDraw.Draw(grande)
    if c == '\x03':
        def curva(p, n=60):
            return [tuple(e * sum(b * q[k] for b, q in zip(
                ((1 - u) ** 3, 3 * u * (1 - u) ** 2, 3 * u * u * (1 - u), u ** 3), p))
                for k in (0, 1)) for u in (i / n for i in range(n + 1))]
        d.polygon(curva(((15, 0), (21, 12), (30, 21), (30, 32))) +
                  curva(((0, 32), (0, 21), (9, 12), (15, 0))), fill=255)
        d.ellipse((0, 17 * e, 30 * e, 47 * e), fill=255)
        #  O reflexo: um arco com as pontas redondas, aberto no azul.
        raio, grossura = 9.5, 3.4
        for k in range(181):
            a = math.radians(95 + 85 * k / 180)
            x, y, m = 15 + raio * math.cos(a), 32 + raio * math.sin(a), grossura / 2
            d.ellipse(((x - m) * e, (y - m) * e, (x + m) * e, (y + m) * e), fill=0)
    else:
        d.rounded_rectangle((5 * e, 0, 17 * e, 40 * e), radius=6 * e, fill=255)
        d.ellipse((0, 26 * e, 22 * e, 48 * e), fill=255)
        d.rounded_rectangle((9 * e, 5 * e, 13 * e, 19 * e), radius=2 * e, fill=0)
    r = tamanho / MEDIDA_DOS_ICONES
    img = grande.resize((max(1, round(w * r)), max(1, round(h * r))), Image.LANCZOS)
    return img, round((w + folga) * r), round(acima * r)

#  A largura de cada painel. As duas letras vão no .h; o ecra.cpp escolhe a
#  do MODELO_DO_ECRA, e o compilador deita fora a outra.
MODELOS = [240, 360]


def abrir(tamanho):
    f = ImageFont.truetype(LETRA, tamanho)
    f.set_variation_by_axes([PESO])
    return f


def avancos(f, caracteres=CARACTERES):
    casa = max(round(f.getlength(c)) for c in ALGARISMOS)
    return {c: (casa if c in ALGARISMOS else round(f.getlength(c))) for c in caracteres}, casa


def escolher_tamanho(largura):
    alvo, t = largura * LARGURA_DA_HORA, 8
    while True:
        a, casa = avancos(abrir(t + 1))
        if 4 * casa + a[':'] > alvo:
            return t
        t += 1


def vlw(tamanho, caracteres=CARACTERES):
    f = abrir(tamanho)
    av, _ = avancos(f, [c for c in caracteres if c >= ' '])
    ascendente, descendente = f.getmetrics()
    cabecalhos, mapas = b'', b''
    for c in caracteres:
        if c == ' ':
            cabecalhos += struct.pack('>7i', ord(c), 0, 0, av[c], 0, 0, 0)
            continue
        if c in '\x02\x03':
            img, avanco, acima = icone(c, tamanho)
            cabecalhos += struct.pack('>7i', ord(c), img.height, img.width, avanco, acima, 0, 0)
            mapas += img.tobytes()
            continue
        x0, y0, x1, y1 = f.getbbox(c, anchor='ls')
        w, h = x1 - x0, y1 - y0
        img = Image.new('L', (w, h), 0)
        ImageDraw.Draw(img).text((-x0, -y0), c, font=f, fill=255, anchor='ls')
        # o algarismo centrado na sua casa
        dx = x0 + (av[c] - round(f.getlength(c))) // 2
        cabecalhos += struct.pack('>7i', ord(c), h, w, av[c], -y0, dx, 0)
        mapas += img.tobytes()
    topo = struct.pack('>6i', len(caracteres), 11, tamanho, 0, ascendente, descendente)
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
    for nome, fracao, caracteres in PEQUENAS:
        t     = round(largura * fracao)
        dados = vlw(t, caracteres)
        print('%d, %s: %d px, %d bytes' % (largura, nome, t, len(dados)))
        partes.append('//  O painel de %d: %d px, %d bytes.\n%s' %
                      (largura, t, len(dados), em_c('%s_%d' % (nome, largura), dados)))

licenca = open(os.path.join(AQUI, 'OFL.txt'), encoding='utf-8').read().splitlines()[0]
cabeca = """// ============================================================================
//  letra_da_hora.h — As letras do ecrã (Nunito Bold, em VLW)
//
//  GERADO por ferramentas/letra_da_hora/gerar.py: não se edita à mão.
//  Os algarismos grandes, o texto, a unidade e o ambiente (com os ícones),
//  com anti-aliasing, no tamanho exato de cada painel. O ecra.cpp lê-as daqui, da flash.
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
