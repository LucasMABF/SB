"""Monta a entrega da JVM em dois zips, na pasta entrega/:

  Grupo<N>_JVM_codigo.zip              fontes, Makefile, README, Doxyfile,
                                       documentação, exemplos e testes
  Grupo<N>_JVM_video_avaliacoes.zip    vídeo, avaliações, atividades e um
                                       LEIA-ME com o link da wiki

Uso (na raiz do repositório):
  python scripts/empacotar.py --grupo 3 --video video.mp4
  make entrega GRUPO=3 VIDEO=video.mp4

Opções:
  --avaliacoes ARQ   tabela de notas preenchida (padrão: docs/AVALIACOES.md).
                     Se for .md, o script confere se está completa e mostra
                     as médias. Também aceita PDF ou outro formato.
  --wiki URL         link da wiki (padrão: o GitHub Pages do repositório)

O código vem do git (arquivos versionados e os novos que não estão no
.gitignore), então build/, out/ e os executáveis ficam de fora.
"""
import argparse
import os
import re
import subprocess
import sys
import zipfile

RAIZ = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
REPOSITORIO = "https://github.com/LucasMABF/SB"
WIKI = "https://lucasmabf.github.io/SB/"
MEMBROS = [
    ("Antonio Coelho", "241038100"),
    ("Daniel Morais", "242042396"),
    ("Gabriel Pinto", "241002331"),
    ("Leonardo Mileo", "241032690"),
    ("Lucas Mendes", "241020750"),
]
EXT_VIDEO = (".mp4", ".mkv", ".mov", ".webm", ".avi")
# Pastas que nunca entram no zip do código, mesmo sem o git.
FORA = {".git", "build", "out", "entrega", "__pycache__"}


def erro(msg):
    print("erro: " + msg, file=sys.stderr)
    sys.exit(1)


def arquivos_do_codigo():
    """Lista os arquivos do repositório, relativos à raiz."""
    try:
        saida = subprocess.run(
            ["git", "ls-files", "--cached", "--others", "--exclude-standard", "-z"],
            cwd=RAIZ, capture_output=True, check=True).stdout
        nomes = [n for n in saida.decode("utf-8").split("\0") if n]
    except (OSError, subprocess.CalledProcessError):
        # Sem git: percorre a pasta, sem as pastas geradas.
        nomes = []
        for pasta, subpastas, arquivos in os.walk(RAIZ):
            subpastas[:] = [d for d in subpastas if d not in FORA]
            for a in arquivos:
                nomes.append(os.path.relpath(os.path.join(pasta, a), RAIZ).replace(os.sep, "/"))
    return sorted(n for n in nomes
                  if n.split("/")[0] not in FORA
                  and not n.lower().endswith(EXT_VIDEO + (".exe", ".o", ".zip"))
                  and os.path.isfile(os.path.join(RAIZ, n)))


def conferir_avaliacoes(caminho):
    """Lê a tabela de docs/AVALIACOES.md, mostra as médias e devolve a lista
    de problemas encontrados (vazia se estiver completa)."""
    nomes = [n for n, _ in MEMBROS]
    linhas = {}
    with open(caminho, encoding="utf-8") as fh:
        for linha in fh:
            celulas = [c.strip() for c in linha.strip().strip("|").split("|")]
            avaliador = re.sub(r"\s*\(.*\)$", "", celulas[0]) if celulas else ""
            if avaliador in nomes and len(celulas) == len(nomes) + 1:
                linhas[avaliador] = celulas[1:]

    problemas = []
    recebidas = {n: [] for n in nomes}
    for i, avaliador in enumerate(nomes):
        if avaliador not in linhas:
            problemas.append("falta a linha de " + avaliador)
            continue
        faltam = []
        for j, avaliado in enumerate(nomes):
            if i == j:
                continue
            valor = linhas[avaliador][j].replace(",", ".")
            try:
                nota = float(valor)
            except ValueError:
                faltam.append(avaliado)
                continue
            if not 0 <= nota <= 10:
                problemas.append("nota de %s para %s fora de 0 a 10: %s" % (avaliador, avaliado, valor))
                continue
            recebidas[avaliado].append(nota)
        if faltam:
            problemas.append("%s não deu nota para: %s" % (avaliador, ", ".join(faltam)))

    print("Médias das notas recebidas:")
    for n in nomes:
        notas = recebidas[n]
        # Média exata (no máximo 3 casas: são 4 notas), sem arredondar 9,625 para 9,62.
        media = ("%.3f" % (sum(notas) / len(notas))).rstrip("0").rstrip(".") if notas else "-"
        print("  %-16s %6s  (%d de 4 notas)" % (n, media, len(notas)))
    return problemas


def leia_me(grupo, wiki, video, avaliacoes):
    linhas = [
        "Grupo %s - JVM (Software Básico, UnB)" % grupo,
        "",
        "Integrantes:",
    ]
    linhas += ["  %s - %s" % m for m in MEMBROS]
    linhas += [
        "",
        "Wiki do projeto (Doxygen, com o diagrama de comunicação entre os módulos):",
        "  " + wiki,
        "Repositório:",
        "  " + REPOSITORIO,
        "",
        "Arquivos deste zip:",
    ]
    if video:
        linhas.append("  %s: vídeo (como compilar, rodar como leitor e como interpretador e"
                      " instruções não implementadas)" % video)
    linhas += [
        "  %s: notas atribuídas por cada membro aos demais" % avaliacoes,
        "  ATIVIDADES_JVM.md: atividades executadas por cada membro",
        "",
        "O código-fonte está no outro zip (Grupo%s_JVM_codigo.zip)." % grupo,
        "",
    ]
    return "\n".join(linhas)


def main():
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(encoding="utf-8")
        sys.stderr.reconfigure(encoding="utf-8")
    p = argparse.ArgumentParser(description="Monta os zips da entrega da JVM.")
    p.add_argument("--grupo", required=True, help="número do grupo, usado no nome dos arquivos")
    p.add_argument("--video", help="arquivo do vídeo (até 5 minutos)")
    p.add_argument("--avaliacoes", default=os.path.join(RAIZ, "docs", "AVALIACOES.md"))
    p.add_argument("--wiki", default=WIKI)
    a = p.parse_args()

    grupo = a.grupo.strip()
    if not grupo:
        erro("informe o número do grupo, ex.: make entrega GRUPO=3")
    if not re.fullmatch(r"[0-9A-Za-z_-]+", grupo):
        erro("o grupo deve ter só letras, números, - ou _: %r" % grupo)
    if a.video and not os.path.isfile(a.video):
        erro("vídeo não encontrado: " + a.video)
    if not os.path.isfile(a.avaliacoes):
        erro("avaliações não encontradas: " + a.avaliacoes)

    destino = os.path.join(RAIZ, "entrega")
    os.makedirs(destino, exist_ok=True)
    avisos = []

    # 1) Código
    zip_codigo = os.path.join(destino, "Grupo%s_JVM_codigo.zip" % grupo)
    nomes = arquivos_do_codigo()
    if "Makefile" not in nomes or not any(n.startswith("src/") for n in nomes):
        erro("rode o script na raiz do repositório da JVM")
    pasta = "Grupo%s_JVM" % grupo
    with zipfile.ZipFile(zip_codigo, "w", zipfile.ZIP_DEFLATED) as z:
        for n in nomes:
            z.write(os.path.join(RAIZ, n), pasta + "/" + n)

    # 2) Vídeo, avaliações e atividades
    if a.avaliacoes.lower().endswith(".md"):
        problemas = conferir_avaliacoes(a.avaliacoes)
        if problemas:
            avisos.append("avaliações incompletas:\n    " + "\n    ".join(problemas))
    nome_aval = "AVALIACOES" + os.path.splitext(a.avaliacoes)[1].lower()
    nome_video = None
    if a.video:
        nome_video = "Grupo%s_JVM_video%s" % (grupo, os.path.splitext(a.video)[1].lower())
    else:
        avisos.append("o vídeo não foi incluído (use --video ARQUIVO ou VIDEO=ARQUIVO)")

    zip_outros = os.path.join(destino, "Grupo%s_JVM_video_avaliacoes.zip" % grupo)
    with zipfile.ZipFile(zip_outros, "w", zipfile.ZIP_DEFLATED) as z:
        if a.video:
            # O vídeo já é comprimido: guardar sem comprimir de novo.
            z.write(a.video, nome_video, compress_type=zipfile.ZIP_STORED)
        z.write(a.avaliacoes, nome_aval)
        z.write(os.path.join(RAIZ, "docs", "ATIVIDADES_JVM.md"), "ATIVIDADES_JVM.md")
        # UTF-8 com BOM: o Bloco de Notas antigo do Windows reconhece os acentos.
        z.writestr("LEIA-ME.txt", "﻿" + leia_me(grupo, a.wiki, nome_video, nome_aval))

    print()
    for caminho in (zip_codigo, zip_outros):
        with zipfile.ZipFile(caminho) as z:
            qtd = len(z.namelist())
        print("%s  (%d arquivos, %.1f MB)" % (os.path.relpath(caminho, RAIZ), qtd,
                                              os.path.getsize(caminho) / 1e6))
    for aviso in avisos:
        print("aviso: " + aviso)
    return 0


if __name__ == "__main__":
    sys.exit(main())
