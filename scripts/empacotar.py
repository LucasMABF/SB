"""Monta a entrega da JVM em um zip, entrega/Grupo<N>_JVM.zip, com:

  codigo/            os fontes (src/), o Makefile e o necessário para os alvos
                     de teste e análise: fuzz/ (harness do libFuzzer), os
                     scripts de teste, examples/ e tests/. Como compilar e
                     rodar está na wiki.
  Grupo<N>_JVM_video.<ext>   o vídeo
  wiki.txt           o link da wiki do projeto
  atividades.txt     as atividades de cada membro (de docs/ATIVIDADES_JVM.md)
  avaliacoes.txt     as notas de cada membro para os demais e as médias
                     (de docs/AVALIACOES.md)

Uso (na raiz do repositório):
  python scripts/empacotar.py --grupo 3 --video video.mp4
  make entrega GRUPO=3 VIDEO=video.mp4
"""
import argparse
import glob
import os
import re
import sys
import zipfile

RAIZ = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
WIKI = "https://lucasmabf.github.io/SB/"
MEMBROS = ["Antonio Coelho", "Daniel Morais", "Gabriel Pinto", "Leonardo Mileo", "Lucas Mendes"]


def erro(msg):
    print("erro: " + msg, file=sys.stderr)
    sys.exit(1)


def celulas(linha):
    return [c.strip() for c in linha.strip().strip("|").split("|")]


def tabela_txt(linhas):
    """Linhas de uma tabela Markdown -> texto com as colunas alinhadas."""
    rows = [celulas(l) for l in linhas if not re.fullmatch(r"\|[-| :]+\|", l.strip())]
    largura = [max(len(r[i]) for r in rows) for i in range(len(rows[0]))]
    return ["  ".join(c.ljust(largura[i]) for i, c in enumerate(r)).rstrip() for r in rows]


def markdown_txt(texto):
    """Markdown simples (títulos, listas e tabelas) -> texto puro."""
    saida, tabela = [], []
    for linha in texto.replace("`", "").splitlines() + [""]:
        if linha.startswith("|"):
            tabela.append(linha)
            continue
        if tabela:
            saida += tabela_txt(tabela)
            tabela = []
        m = re.match(r"(#+) (.*)", linha)
        if m:
            saida += [m.group(2), ("=" if len(m.group(1)) == 1 else "-") * len(m.group(2))]
        else:
            saida.append(linha)
    return "\n".join(saida).rstrip() + "\n"


def avaliacoes_txt(caminho):
    """Lê a tabela de notas, confere se está completa e devolve o texto com as médias."""
    notas = {}
    with open(caminho, encoding="utf-8") as fh:
        for linha in fh:
            c = celulas(linha)
            avaliador = re.sub(r"\s*\(.*\)$", "", c[0])
            if avaliador in MEMBROS and len(c) == len(MEMBROS) + 1:
                notas[avaliador] = c[1:]

    recebidas = {n: [] for n in MEMBROS}
    for i, avaliador in enumerate(MEMBROS):
        if avaliador not in notas:
            erro("falta a linha de %s em %s" % (avaliador, caminho))
        for j, avaliado in enumerate(MEMBROS):
            if i == j:
                continue
            try:
                nota = float(notas[avaliador][j].replace(",", "."))
            except ValueError:
                erro("%s não deu nota para %s" % (avaliador, avaliado))
            if not 0 <= nota <= 10:
                erro("nota de %s para %s fora de 0 a 10" % (avaliador, avaliado))
            recebidas[avaliado].append(nota)

    grade = ["| Avaliador \\ Avaliado | " + " | ".join(MEMBROS) + " |", "|---|"]
    grade += ["| %s | %s |" % (n, " | ".join(notas[n])) for n in MEMBROS]
    texto = ["Avaliação individual entre os membros (notas de 0 a 10)", "",
             "Cada linha é de quem avalia; cada coluna é de quem é avaliado.", ""]
    texto += tabela_txt(grade)
    texto += ["", "Nota de participação (média das notas recebidas dos demais):"]
    for n in MEMBROS:
        media = sum(recebidas[n]) / len(recebidas[n])
        texto.append("  %-16s %s" % (n, ("%.2f" % media).rstrip("0").rstrip(".")))
    print("\n".join(texto[4:]))
    return "\n".join(texto) + "\n"


def main():
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(encoding="utf-8")
        sys.stderr.reconfigure(encoding="utf-8")
    p = argparse.ArgumentParser(description="Monta o zip da entrega da JVM.")
    p.add_argument("--grupo", required=True, help="número do grupo, usado no nome dos arquivos")
    p.add_argument("--video", required=True, help="arquivo do vídeo (até 5 minutos)")
    a = p.parse_args()

    grupo = a.grupo.strip()
    if not re.fullmatch(r"[0-9A-Za-z_-]+", grupo):
        erro("informe o número do grupo, ex.: make entrega GRUPO=3 VIDEO=video.mp4")
    if not os.path.isfile(a.video):
        erro("vídeo não encontrado: " + a.video)

    pasta = "Grupo%s_JVM" % grupo
    # make, make test, make cppcheck e make fuzz funcionam com estes arquivos.
    padroes = ["Makefile", "src/*.c", "src/*.h", "fuzz/*.c", "scripts/run_examples.sh",
               "scripts/run_jvm_tests.sh", "examples/*.class", "tests/classes/*.class",
               "tests/java/*.java", "tests/esperado/*"]
    fontes = []
    for p in padroes:
        fontes += sorted(os.path.relpath(f, RAIZ).replace(os.sep, "/")
                         for f in glob.glob(os.path.join(RAIZ, p)))
    with open(os.path.join(RAIZ, "docs", "ATIVIDADES_JVM.md"), encoding="utf-8") as fh:
        atividades = markdown_txt(fh.read())
    avaliacoes = avaliacoes_txt(os.path.join(RAIZ, "docs", "AVALIACOES.md"))

    os.makedirs(os.path.join(RAIZ, "entrega"), exist_ok=True)
    destino = os.path.join(RAIZ, "entrega", pasta + ".zip")
    with zipfile.ZipFile(destino, "w", zipfile.ZIP_DEFLATED) as z:
        for n in fontes:
            z.write(os.path.join(RAIZ, n), "%s/codigo/%s" % (pasta, n))
        # O vídeo já é comprimido: guardar sem comprimir de novo.
        z.write(a.video, "%s/%s_video%s" % (pasta, pasta, os.path.splitext(a.video)[1].lower()),
                compress_type=zipfile.ZIP_STORED)
        # UTF-8 com BOM: o Bloco de Notas antigo do Windows reconhece os acentos.
        z.writestr(pasta + "/wiki.txt", "﻿Wiki do projeto: " + WIKI + "\n")
        z.writestr(pasta + "/atividades.txt", "﻿" + atividades)
        z.writestr(pasta + "/avaliacoes.txt", "﻿" + avaliacoes)

    with zipfile.ZipFile(destino) as z:
        print("\n%s  (%d arquivos, %.1f MB)" % (os.path.relpath(destino, RAIZ), len(z.namelist()),
                                                os.path.getsize(destino) / 1e6))
    return 0


if __name__ == "__main__":
    sys.exit(main())
