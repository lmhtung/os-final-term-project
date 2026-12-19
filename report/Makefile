main.pdf: main.tex chapters/*.tex tables/*.tex figures/*
	latexmk -xelatex -interaction=nonstopmode -halt-on-error main.tex
clean:
	latexmk -C
