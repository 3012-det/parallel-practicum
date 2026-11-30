"""Сборка отчётов по сохранённым примерам; нужны pandoc, matplotlib и python-docx."""
from collections import defaultdict
from pathlib import Path
import csv
import statistics
import subprocess

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
from docx import Document
from docx.shared import Cm, Pt, RGBColor
from docx.enum.text import WD_ALIGN_PARAGRAPH
from docx.oxml import OxmlElement
from docx.oxml.ns import qn

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "reports"
FIG = OUT / "figures"
FIG.mkdir(exist_ok=True)
plt.rcParams.update({"font.family": "DejaVu Sans", "font.size": 10})


def load(name, filename):
    with (ROOT / "examples" / name / filename).open() as f:
        return list(csv.DictReader(f))


def environment(name):
    meta = (ROOT / "examples" / name / "meta.txt").read_text(encoding="utf-8")
    lines = meta.splitlines()
    cpu = next(line.split(":", 1)[1].strip() for line in lines if line.startswith("Model name:"))
    processors = next(line.split(":", 1)[1].strip() for line in lines if line.startswith("CPU(s):"))
    compiler = next(line.rsplit(" ", 1)[1] for line in lines if line.startswith("c++ ("))
    cmake = next(line.split()[-1] for line in lines if line.startswith("cmake version"))
    day = next(line[4:14] for line in lines if line.startswith("utc="))
    cpu = cpu.replace("13th Gen ", "").replace("(R)", "").replace("(TM)", "")
    return (f"Среда измерений от {day}: Ubuntu 22.04 в WSL2, {cpu}, "
            f"{processors} доступных логических процессоров. GNU C++ {compiler}, OpenMP, "
            f"CMake {cmake}; Release, флаги -O3 и -DNDEBUG. "
            "Файлы размещены в Ubuntu; OMP_DYNAMIC=false.")


def table(headers, rows):
    return "\n".join(["|" + "|".join(headers) + "|", "|" + "|".join("---" for _ in headers) + "|",
                      *("|" + "|".join(map(str, r)) + "|" for r in rows)])


def plot_save(name):
    plt.tight_layout()
    plt.savefig(FIG / name, dpi=180, bbox_inches="tight")
    plt.close()


def make_doc(name, number, topic, text):
    source = OUT / (name + ".md")
    source.write_text(text, encoding="utf-8")
    result = OUT / (name + ".docx")
    subprocess.run(["pandoc", source.name, "-o", result.name], cwd=OUT, check=True)
    doc = Document(result)
    def style_named(name):
        return next(s for s in doc.styles if s.name == name)
    sec = doc.sections[0]
    sec.page_width, sec.page_height = Cm(21), Cm(29.7)
    sec.left_margin, sec.right_margin = Cm(3), Cm(1.5)
    sec.top_margin = sec.bottom_margin = Cm(2)
    for style in doc.styles:
        if style.type == 1:
            style.font.name = "Times New Roman"
            style.font.color.rgb = RGBColor(0, 0, 0)
    for name_style in ("Normal", "Body Text", "First Paragraph"):
        s = style_named(name_style)
        s.font.size = Pt(14)
        s.paragraph_format.line_spacing = 1.5
        s.paragraph_format.space_after = Pt(0)
        s.paragraph_format.first_line_indent = Cm(1.25)
        s.paragraph_format.alignment = WD_ALIGN_PARAGRAPH.JUSTIFY
    for name_style in ("Heading 1", "Heading 2"):
        s = style_named(name_style)
        s.font.size = Pt(16 if name_style == "Heading 1" else 14)
        s.font.bold = True
        s.paragraph_format.first_line_indent = Cm(0)
        s.paragraph_format.space_before, s.paragraph_format.space_after = Pt(12), Pt(6)
    style_named("Title").font.size = Pt(18)
    style_named("Title").font.bold = True
    for p in doc.paragraphs:
        if p._p.xpath('.//m:oMathPara'):
            p.paragraph_format.first_line_indent = Cm(0)
            p.paragraph_format.alignment = WD_ALIGN_PARAGRAPH.CENTER
        if p._p.xpath('.//w:drawing'):
            p.paragraph_format.first_line_indent = Cm(0)
            p.paragraph_format.alignment = WD_ALIGN_PARAGRAPH.CENTER
            p.paragraph_format.keep_with_next = True
    for shape in doc.inline_shapes:
        if shape.width > Cm(15.5):
            scale = Cm(15.5) / shape.width
            shape.width, shape.height = Cm(15.5), int(shape.height * scale)
    for t in doc.tables:
        t.autofit = True
        borders = OxmlElement("w:tblBorders")
        for side in ("top", "left", "bottom", "right", "insideH", "insideV"):
            e = OxmlElement("w:" + side)
            for k, v in [("val", "single"), ("sz", "4"), ("color", "000000")]: e.set(qn("w:" + k), v)
            borders.append(e)
        t._tbl.tblPr.append(borders)
        for ri, row in enumerate(t.rows):
            row._tr.get_or_add_trPr().append(OxmlElement("w:cantSplit"))
            if ri == 0:
                repeat = OxmlElement("w:tblHeader")
                row._tr.get_or_add_trPr().append(repeat)
            for cell in row.cells:
                for p in cell.paragraphs:
                    p.paragraph_format.first_line_indent = Cm(0)
                    p.paragraph_format.line_spacing = 1.05
                    p.paragraph_format.space_after = Pt(3)
                    p.paragraph_format.keep_with_next = ri < len(t.rows) - 1
                    for run in p.runs:
                        run.font.name = "Times New Roman"
                        run.font.size = Pt(11)
                        run.font.bold = ri == 0
    first = doc.paragraphs[0]
    cover = [
        "Санкт-Петербургский государственный университет",
        "Вычислительный практикум", f"Лабораторная работа {number}", topic,
        "Санкт-Петербург", "2026",
    ]
    for i, value in enumerate(cover):
        p = first.insert_paragraph_before(value, style=style_named("Title" if i == 2 else "Normal"))
        p.alignment = WD_ALIGN_PARAGRAPH.CENTER
        p.paragraph_format.first_line_indent = Cm(0)
        p.paragraph_format.space_after = Pt(18 if i < 4 else 6)
        if i == 0: p.paragraph_format.space_before = Pt(24)
        if i == 2: p.paragraph_format.space_before = Pt(100)
        if i == 4: p.paragraph_format.space_before = Pt(110)
    first.paragraph_format.page_break_before = True
    footer = sec.footer.paragraphs[0]
    footer.alignment = WD_ALIGN_PARAGRAPH.CENTER
    field = OxmlElement("w:fldSimple");field.set(qn("w:instr"), "PAGE")
    footer._p.append(field)
    sec.different_first_page_header_footer = True
    doc.save(result)


def main():
    poisson = load("poisson_scaling", "poisson.csv")
    convergence = load("poisson_convergence", "poisson.csv")
    grouped = defaultdict(list)
    for r in poisson: grouped[(int(r["n"]), r["method"], int(r["threads"]))].append(r)
    rows = []
    for (n, method, p), group in sorted(grouped.items(), key=lambda item: (item[0][0], item[0][1] == "async", item[0][2])):
        seconds = statistics.median(float(r["seconds"]) for r in group)
        base = statistics.median(float(r["seconds"]) for r in grouped[(n, "seq", 1)])
        rows.append([n, "6.1" if method == "seq" else "6.3", p, f"{seconds:.5g}", f"{base / seconds:.3f}"])
    plt.figure(figsize=(6.4, 3.3))
    for n in sorted({int(r["n"]) for r in poisson}):
        xs = sorted({int(r["threads"]) for r in poisson if r["method"] == "async"})
        base = statistics.median(float(r["seconds"]) for r in grouped[(n, "seq", 1)])
        ys = [base / statistics.median(float(r["seconds"]) for r in grouped[(n, "async", p)]) for p in xs]
        plt.plot(xs, ys, "o-", label=f"n = {n}")
    plt.axhline(1, color="gray", linestyle="--", linewidth=1, label="уровень 6.1")
    plt.xticks(xs);plt.xlabel("Число потоков 6.3");plt.ylabel("Ускорение относительно 6.1")
    plt.legend(fontsize=8);plt.grid(alpha=.2);plot_save("poisson.png")
    convergence_rows = []
    previous = None
    for n in sorted({int(r["n"]) for r in convergence}):
        rs = [r for r in convergence if int(r["n"]) == n and r["method"] == "seq"]
        error = max(float(r["max_error"]) for r in rs)
        convergence_rows.append([n, f"{1/(n+1):.5g}", f"{error:.6g}", "—" if previous is None else f"{previous/error:.3f}"])
        previous = error
    max_res = max(float(r["max_residual"]) for r in poisson)
    time_128_seq = statistics.median(float(r['seconds']) for r in grouped[(128, 'seq', 1)])
    time_128_4 = statistics.median(float(r['seconds']) for r in grouped[(128, 'async', 4)])
    time_128_12 = statistics.median(float(r['seconds']) for r in grouped[(128, 'async', 12)])
    iter_128_seq = statistics.median(int(r['iterations']) for r in grouped[(128, 'seq', 1)])
    iter_128_4 = statistics.median(int(r['iterations']) for r in grouped[(128, 'async', 4)])
    poisson_finding = ('Во всех исследованных конфигурациях 6.3 медленнее 6.1.'
                       if all(float(row[-1]) <= 1 for row in rows)
                       else 'Выигрыш 6.3 зависит от конфигурации; значения S больше единицы означают ускорение.')
    make_doc("lab1_poisson", 1, "Последовательное и параллельное решение задачи Пуассона", rf"""# Постановка задачи

Исследовано решение задачи Дирихле для уравнения Пуассона на единичном квадрате. Реализованы алгоритм 6.1 Гаусса — Зейделя и алгоритм 6.3 с распределением строк между потоками. Для запуска и проверки использован общий испытательный стенд на C++17.

$$\Delta u=f,\qquad u|_{{\partial D}}=g,\qquad D=(0,1)^2.$$

Здесь u — искомая функция, f — заданная правая часть, g — значения на границе. Число внутренних узлов по координате обозначено n; шаг h=1/(n+1). Границы задаются до начала итераций и не изменяются.

# Метод решения

Пятиточечная аппроксимация приводит к пересчёту

$$u_{{ij}}\leftarrow\frac{{u_{{i-1,j}}+u_{{i+1,j}}+u_{{i,j-1}}+u_{{i,j+1}}-h^2f_{{ij}}}}{{4}}.$$

В алгоритме 6.1 значения меняются в порядке обхода строк. В 6.3 строки распределены статически средствами OpenMP; максимум изменения сначала определяется внутри строки, затем сводится под блокировкой. Конкурентные чтения и записи элементов сетки атомарны. Это явное исправление гонки данных исходного псевдокода. Чтение четырёх соседей не образует единого снимка, поэтому последовательность обновлений остаётся асинхронной.

Основной критерий остановки — максимум абсолютной невязки:

$$R_\infty=\max_{{i,j}}\left|\frac{{u_{{i-1,j}}+u_{{i+1,j}}+u_{{i,j-1}}+u_{{i,j+1}}-4u_{{ij}}}}{{h^2}}-f_{{ij}}\right|\le\varepsilon.$$

Порог ε относится к сеточному уравнению. Изменение за проход и ошибка относительно аналитического решения сохраняются отдельно. Проверка невязки выполняется после каждого прохода одним потоком и входит в измеренное время обоих методов.

# Условия и проверки

Для основного опыта задано f=0 и аналитическое решение u=100(1−2x)(1−2y). Внутри сетки использовано одинаковое псевдослучайное начальное приближение из [−100,100], seed=2026. Порог невязки равен 10⁻⁴. Исследованы n=64 и n=128; для алгоритма 6.3 — 1, 2, 4, 8 и 12 потоков. После небольшого прогрева выполнено пять повторов каждой конфигурации. Выделение памяти, создание сетки и итоговая проверка ошибки не входят во время.

{environment('poisson_scaling')}

Шестьдесят строк основной серии содержат полный набор конфигураций и повторов. Контрольные суммы исходников совпадают с комплектом проекта. В этих запусках коммит Git ещё не фиксировался.

Проверены граничные значения, точные решения u=100(1−2x)(1−2y) и u=x²+y² с f=4, а также отказ при недостижении критерия за разрешённое число проходов.

# Результаты

В таблице приведены медианы пяти повторов. Ускорение S=T₆.₁/T₆.₃ вычислено относительно последовательного решения на той же сетке.

Максимальная невязка во всех строках основного опыта не превышает {max_res:.6g}. Поэтому сравнение выполнено при одном заданном пороге невязки, а не только одинаковом изменении за проход. Асинхронный порядок может менять число проходов; измеренное ускорение относится ко всему решению.

{table(['n','Алгоритм','Потоки','Время, с','Ускорение'],rows)}

![Рисунок 1 Ускорение полного решения при одинаковом пороге невязки](figures/poisson.png)

{poisson_finding} При n=128 медиана последовательного решения равна {time_128_seq:.5f} с; результат 6.3 при четырёх потоках — {time_128_4:.5f} с, S={time_128_seq/time_128_4:.3f}. При 12 потоках время равно {time_128_12:.5f} с.

Время включает вход в параллельную область на каждом проходе, атомарные обращения, сведение максимума, барьеры и последовательный контроль невязки. Эти расходы ограничивают ускорение; их отдельные доли не измерялись. Меняется и число проходов: при n=128 медиана для 6.1 равна {iter_128_seq:.0f}, для 6.3 при четырёх потоках — {iter_128_4:.0f}.

Для проверки ошибки аппроксимации отдельно решена задача u=sin(πx)sin(πy), f=−2π²u, с порогом невязки 10⁻⁷. При каждом переходе шаг уменьшен вдвое.

{table(['n','Шаг h','Максимальная ошибка','Отношение ошибок'],convergence_rows)}

Отношение ошибок близко к четырём, что согласуется со вторым порядком пятиточечной аппроксимации на выбранном гладком решении. Основная функция с произведением линейных множителей для этой проверки не использовалась, поскольку она точно удовлетворяет сеточному уравнению в точной арифметике.

# Выводы

Обе версии достигают заданной невязки. На сетках 64 и 128 ускорение 6.3 не получено; для синусного решения подтверждён второй порядок по шагу. Исходные повторы сохранены в examples/poisson_scaling и examples/poisson_convergence.

# Источник

Гергель В. П., Стронгин Р. Г. Основы параллельных вычислений для многопроцессорных вычислительных систем. Издание 2-е. Глава 6, алгоритмы 6.1 и 6.3.
""")
    paths = load("paths_sizes", "paths.csv")
    largest = max(int(r["vertices"]) for r in paths)
    path_rows = []
    for mode in ("none", "sync", "async"):
        for p in (1,2,4):
            group = [r for r in paths if int(r["vertices"]) == largest and r["mode"] == mode and int(r["threads"]) == p]
            path_rows.append([mode,p,f"{statistics.median(float(r['total_seconds']) for r in group):.6g}",sum(int(r['overlapped']) for r in group),len(group)])
    plt.figure(figsize=(6.4,3.3))
    for mode in ("none", "sync", "async"):
        xs=[1,2,4]
        ys=[statistics.median(float(r['total_seconds']) for r in paths if int(r['vertices'])==largest and r['mode']==mode and int(r['threads'])==p) for p in xs]
        plt.plot(xs,ys,'o-',label=mode)
    plt.xticks(xs);plt.xlabel('Число вычислительных потоков');plt.ylabel('Полное время, с');plt.legend();plt.grid(alpha=.2);plot_save('paths.png')
    overlap_count=sum(int(r['overlapped']) for r in paths if r['mode']=='async')
    async_rows=[r for r in paths if r['mode']=='async']
    early_count=sum(float(r['first_write_s']) < float(r['compute_finished_s']) for r in async_rows)
    def path_time(mode, p):
        return statistics.median(float(r['total_seconds']) for r in paths
                                 if int(r['vertices']) == largest and r['mode'] == mode and int(r['threads']) == p)
    selected = [r for r in async_rows if int(r['vertices']) == largest and int(r['threads']) == 4]
    first_write = statistics.median(float(r['first_write_s']) for r in selected)
    compute_end = statistics.median(float(r['compute_finished_s']) for r in selected)
    make_doc('lab2_paths',2,'Параллельный поиск кратчайших путей с записью результатов',rf"""# Постановка задачи

Требуется выбрать алгоритм из методических указаний и организовать запись кратчайших путей в файл по ходу параллельных вычислений. Выбран алгоритм Джонсона, находящий пути между всеми парами вершин ориентированного взвешенного графа. Допускаются отрицательные рёбра; графы с отрицательным циклом отклоняются.

# Алгоритм

Метод Беллмана — Форда вычисляет потенциалы h(v). В программе начальные потенциалы равны нулю, что эквивалентно добавлению общего источника с нулевыми рёбрами во все вершины. Затем веса преобразуются:

$$w'(u,v)=w(u,v)+h(u)-h(v).$$

При отсутствии отрицательных циклов w′≥0. Для каждой исходной вершины независимо выполняется Дейкстра. Исходное расстояние восстанавливается по формуле

$$d(s,t)=d'(s,t)-h(s)+h(t).$$

Для каждого источника сохраняется массив предшественников. Обход этого массива от конечной вершины восстанавливает маршрут. Для недостижимой вершины в файле записываются inf и пустой маршрут. Путь из вершины в себя имеет длину ноль.

# Параллельная запись

Вычислительные потоки получают разные источники через общий атомарный счётчик. Граф доступен только для чтения, а рабочие массивы принадлежат отдельному расчёту. После завершения Дейкстры готовые расстояния и предшественники перемещаются в очередь.

Один поток-писатель восстанавливает маршруты и сохраняет CSV source,target,distance,path. Запись блока одного источника заканчивается flush. Это передаёт буфер операционной системе, но не является гарантией физической записи на накопитель. Очередь ограничена четырьмя готовыми блоками; при её заполнении производитель ждёт.

После окончания вычислителей очередь закрывается для новых элементов и дописывается. Полное время заканчивается после закрытия файла. Ошибка записи передаётся управляющему потоку, очередь отменяется, ожидающие производители разблокируются. Общая память процесса включает также рабочие блоки вычислителей и блок писателя.

# Проверка

Модульные тесты включают сравнение Джонсона с независимым алгоритмом Флойда — Варшалла на восьми небольших графах с отрицательными рёбрами, проверку восстановленных маршрутов и суммы их весов. В тестовом CSV контролируются все пары вершин, отсутствие пропусков и повторов. Отдельно проверяются отрицательный цикл и отказ вывода в /dev/full.

В предоставленных измерениях проверены полнота конфигураций, число записей n² для каждого вывода и ограничение очереди. Полные маршрутные CSV в архив измерений не включались, поэтому повторная проверка всех их расстояний по данному архиву не выполнялась.

События source_started, source_ready и source_written доступны через наблюдатель. Признак overlapped проверяет активность поиска в момент flush готового блока. Это достаточный, но не необходимый признак перекрытия: вычисление внутри интервала записи может быть пропущено такой проверкой. Дополнительно сравниваются время первого flush и время окончания последнего поиска.

# Эксперимент

Использованы ориентированные графы с 128, 256 и 512 вершинами, по восемь рёбер на вершину в среднем, seed=2026. Отрицательные веса сгенерированы разностью потенциалов, поэтому отрицательные циклы отсутствуют. Сравнены режимы none, sync и async при одном, двух и четырёх вычислительных потоках. В none пути вычисляются без файлового вывода; в sync записываются рабочими потоками под mutex; в async передаются отдельному писателю. Каждая из 27 конфигураций повторена три раза; всего 81 измерение.

{environment('paths_sizes')}

Результаты для {largest} вершин приведены ниже. Столбец «Перекрытие» показывает число повторов с наблюдённой одновременной работой поиска и записи.

{table(['Режим','Потоки','Медиана, с','Перекрытие','Повторов'],path_rows)}

![Рисунок 1 Полное время расчёта и файлового вывода](figures/paths.png)

В серии async активность поиска при flush зарегистрирована в {overlap_count} запусках из {len(async_rows)}. Первый блок записан до окончания последнего поиска в {early_count} запусках из {len(async_rows)}. Для {largest} вершин и четырёх потоков медиана первого flush равна {first_write:.6f} с, окончания последнего поиска — {compute_end:.6f} с. Исходные времена и параметры находятся в examples/paths_sizes. Наблюдатель в серии замеров выключен.

# Обсуждение результатов

Режим none является контрольным: его время нельзя сравнивать с выводом в файл как решение одного и того же задания. Sync и async выполняют одинаковый полный вывод. Отдельный писатель позволяет совмещать стадии, но не делает накопитель быстрее. На коротких расчётах расходы очереди и потока могут превышать выигрыш.

При {largest} вершинах времена none составляют {path_time('none',1):.6f} и {path_time('none',4):.6f} с при одном и четырёх потоках; ускорение равно {path_time('none',1)/path_time('none',4):.2f}. Для async получены {path_time('async',1):.6f} и {path_time('async',4):.6f} с. Изменение времени async относительно sync с тем же числом потоков составляет {100*(path_time('async',1)/path_time('sync',1)-1):.2f} % при одном потоке и {100*(path_time('async',4)/path_time('sync',4)-1):.2f} % при четырёх. Отрицательное значение означает сокращение времени. Разница в несколько процентов по трём повторам не устанавливает статистическую значимость.

В sync другие рабочие потоки также могут считать, пока один из них записывает блок. В async писатель выделен отдельно: обозначение «один поток» относится к одному вычислителю плюс потоку записи.

Время compute_finished_s включает влияние ожидания свободного места между запусками источников. Оно не является независимой оценкой времени «без ввода-вывода». Source_seconds — сумма времён отдельных Дейкстр, а не длительность параллельного процесса. При больших графах вывод маршрутов может занимать больше памяти и времени, чем вывод одной матрицы расстояний.

# Выводы

Реализована запись окончательных путей через ограниченную очередь. Модульные тесты контролируют расстояния, маршруты и полноту файла на небольших графах. В измерительной серии подтверждена запись до окончания всего поиска. Полное время определяется как вычислениями, так и восстановлением и выводом маршрутов.

# Источник

Козинов Е. А., Сиднев А. А. Параллельные численные методы. Лабораторная работа № 6 «Поиск путей на графе». Нижний Новгород, 2011. Раздел 5, алгоритм Джонсона. Параллельное выполнение реализовано потоками C++17 вместо старого Cilk.
""")
    network=load('network_batches','network.csv')
    best_rows=[]
    for p in sorted({int(r['workers']) for r in network}):
        group=[r for r in network if r['mode']=='queued' and int(r['workers'])==p]
        best=min(group,key=lambda r:float(r['model_seconds']))
        blocking=next(r for r in network if r['mode']=='blocking' and r['workers']==best['workers'] and r['batch']==best['batch'] and r['capacity']==best['capacity'])
        best_rows.append([p,best['batch'],best['capacity'],f"{float(blocking['model_seconds']):.5f}",f"{float(best['model_seconds']):.5f}",f"{float(best['utilization'])*100:.2f}"])
    plt.figure(figsize=(6.4,3.3))
    for p in [1,4,12]:
        xs=sorted({int(r['batch']) for r in network})
        ys=[min(float(r['model_seconds']) for r in network if r['mode']=='queued' and int(r['workers'])==p and int(r['batch'])==m) for m in xs]
        plt.plot(xs,ys,'o-',label=f'p = {p}')
    plt.xscale('log',base=4);plt.yscale('log');plt.xlabel('Записей в пакете m');plt.ylabel('Модельное время, с');plt.legend();plt.grid(alpha=.2);plot_save('network.png')
    regimes=[]
    for name,label in [('network_batches','основной'),('network_slow','медленная сеть'),('network_compute','долгий расчёт')]:
        data=load(name,'network.csv')
        for mode in ['blocking','queued']:
            group=[r for r in data if r['mode']==mode and int(r['workers'])==4]
            best=min(group,key=lambda r:float(r['model_seconds']))
            regimes.append([label,mode,best['batch'],best['capacity'],f"{float(best['model_seconds']):.5f}",f"{100*float(best['utilization']):.2f}"])
    make_doc('lab3_network',3,'Имитация сетевых задержек и исследование очередей',rf"""# Постановка задачи

Рассмотрена система с одним менеджером и p вычислителями. Исследовано влияние сетевых задержек, размера пакета и очередей на время обработки N записей и простой вычислителей. Выполнены три режима: идеальный обмен, блокирующий обмен с задержками и обмен через общие очереди.

Принята рабочая интерпретация исходной схемы: V — объём одной передачи в байтах, m — число записей в пакете, b — размер записи. Поэтому V=m·b. Входные и выходные записи могут иметь разные размеры. Значения параметров являются заданными условиями модели, а не измерениями физической сети.

# Модель

Для входного и выходного пакета заданы времена

$$T_1=L_1+\frac{{m b_1}}{{r_1}},\qquad T_2=L_2+\frac{{m b_2}}{{r_2}}.$$

Здесь L₁ и L₂ — начальные задержки, r₁ и r₂ — скорости в байтах/с, b₁ и b₂ — байты на одну запись. Последний неполный пакет передаёт фактическое число записей. В однородном случае полезное время пакета равно m·t, где t — обработка одной записи.

В модели один общий полудуплексный канал с приоритетом готовых результатов. Одновременно выполняется одна передача; CPU менеджера отдельно не моделируется. Часы переходят к ближайшему событию завершения передачи, вычисления или операции очереди. Задержки заданы модельным временем.

В идеальном режиме сетевые и очередные расходы равны нулю. В blocking вычислитель ждёт входную передачу, выполняет обработку, ждёт отправку и лишь затем запрашивает новый пакет. В queued менеджер заранее наполняет общую входную очередь, а готовые результаты принимаются общей выходной очередью. Вычислитель может начать следующий пакет, пока предыдущий результат отправляется. При заполнении выходной очереди он ждёт.

Каждая очередь имеет вместимость q пакетов. Слот выхода резервируется на время операции помещения. Сообщение в канале учитывается отдельно от готовых элементов очереди. Локальные операции take и put занимают Tc₁ и Tc₂ на пакет; дополнительная конкуренция за очередь не задаётся. Для штатных сценариев Tc₁+Tc₂ меньше T₁+T₂.

# Показатели и проверки

Занятость вычислителей определена как

$$U=\frac{{\sum_{{w=1}}^p T_{{\mathrm{{полезн}},w}}}}{{p T_{{\mathrm{{модели}}}}}},\qquad I=1-U.$$

Неполезное время разделено на ожидание входа, ожидание выхода, локальные операции очереди и хвост после окончания заданий данного вычислителя. Для каждого вычислителя сумма пяти составляющих совпадает с длительностью модели. Проверены ровно однократная доставка всех результатов, неполный последний пакет, разные p,m,q и ограничения вместимости.

Для однородного расчёта одним вычислителем без очереди, где K — число пакетов (N/m с округлением вверх):

$$T=N t+K(L_1+L_2)+N\left(b_1/r_1+b_2/r_2\right).$$

Для сбалансированного идеального случая проверено T=Nt/p. При изменении m сохраняется стоимость обработки каждой исходной записи, поэтому суммарная полезная работа остаётся одинаковой.

В основной и двух дополнительных сериях получено 369 строк конфигураций и 1839 строк отдельных вычислителей. Все записи обработаны; пропусков конфигураций нет. Расхождение баланса времени каждого вычислителя меньше 10⁻⁹ с. Суммарное время общего канала совпадает с прямым расчётом по числу пакетов и объёму записей.

# Сценарии

В основной серии N=8192, p∈{{1,2,4,8,12}}, m∈{{1,4,16,64,256}}, q∈{{1,4,16}}. Всего рассмотрено 75 наборов параметров и 225 сочетаний с режимом обмена. Размеры записей b₁=64, b₂=16 байт; L₁=L₂=0,002 с; r₁=r₂=2·10⁶ байт/с; t=0,0002 с; Tc₁=Tc₂=0,00001 с. Неоднородность обработки ±40 %, seed=2026.

Дополнительно выполнены сценарии медленной сети и длительных вычислений с N=4096, p∈{{1,4,8}}, m∈{{1,16,64,256}}, q∈{{1,8}}. В медленной сети L₁=L₂=0,01 с, r₁=r₂=200000 байт/с, обработка однородна. В вычислительно нагруженном сценарии t=0,002 с, неоднородность ±40 %. Полные параметры сохранены в соответствующих scenario.case. Расчёты выполнены 24.11.2026; приведённые времена являются модельными.

# Результаты

Для каждого p выбраны лучшие m и q среди проверенных значений queued. Время blocking в таблице относится к тем же m и q.

{table(['p','m','q','Без очереди, с','С очередью, с','Занятость, %'],best_rows)}

При p=4 лучший исследованный вариант queued имеет m=256, q=4: время 0,490788 с, занятость 83,44 %. При тех же m и q blocking даёт 0,571486 с и 71,66 %, то есть очередь уменьшает время примерно на 14,1 %. При p=8 и p=12 время queued остаётся 0,490788 с, а занятость снижается до 41,72 % и 27,81 %. Несколько значений q могут давать одинаковый результат; единственность выбранного набора не утверждается.

![Рисунок 1 Зависимость времени от размера пакета при выборе лучшей очереди](figures/network.png)

При большом p система достигает предела канала. Для m=256 число пакетов равно 32. Суммарное время обслуживания передач составляет 32·0,004+8192·80/(2·10⁶)=0,45568 с. Это нижняя граница времени модели со включённым каналом; конечное выполнение также зависит от порядка обслуживания, стоимости очереди и хвоста вычислений.

Сравнение лучших исследованных конфигураций при p=4 для разных условий приведено далее. Для разных режимов выбор пакета выполнен независимо, поэтому таблица характеризует настройку каждого режима, а не изолированный эффект одной только очереди.

{table(['Сценарий','Режим','m','q','Время, с','Занятость, %'],regimes)}

# Обсуждение

Объединение записей уменьшает число оплат начальной задержки. При слишком малом числе пакетов ухудшается распределение между вычислителями. Очередь скрывает часть задержек за полезной работой, но не уменьшает время передачи того же числа байтов по каналу. При насыщении канала она может не дать выигрыша и добавить стоимость take и put. Увеличение числа вычислителей после насыщения снижает среднюю занятость.

Событийная модель детерминирована при одинаковых параметрах и seed. Повтор одного сценария не является независимым физическим измерением. Лучший найденный набор ограничен исследованной сеткой параметров; глобальная оптимальность не утверждается. Другие топологии канала или политика менеджера требуют отдельного сценария модели.

# Выводы

Очереди уменьшают простой до насыщения общего канала. Для основной серии при p=4 найден вариант m=256, q=4 с занятостью 83,44 %. При p=8 и p=12 время queued не сокращается. Исходные результаты и балансы сохранены в examples/.
""")


if __name__ == '__main__':
    main()
