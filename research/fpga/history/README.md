# Research history report sources

The formal LaTeX report accompanies the [master Markdown report](../../../docs/fpga-master-research-history.md).

From this directory, with Python 3, matplotlib and either Tectonic 0.15 or a full TeX distribution:

~~~text
python figures.py
tectonic --keep-logs report.tex
~~~

Alternatively run latexmk -pdf -halt-on-error report.tex. The bibliography is processed by BibTeX. Figures are generated as PDF for LaTeX and SVG for Markdown. historical.csv records the historical summaries and profiles.csv records the two reported warm values together with protocol, route and simulation numbers. A blank cell means missing or inapplicable evidence. B0 wire counts are historical supplied counts. All other wire rows are analytical minima. The projection uses 1,178 bytes for a warm request and a hypothetical 0.5 ms service allowance.

Individual UART traces, variance, polling distributions and physical cold latency are excluded until captured data can support them. Use the [evidence inventory](../evidence.md) and [raw UART analyzer](../analyze_uart.py) for later statistical additions.
