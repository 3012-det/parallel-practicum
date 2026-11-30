# Git и открытый репозиторий GitHub

Git хранит историю на компьютере. GitHub хранит её удалённую копию и
запускает проверки. Сначала проект можно полностью проверить без аккаунта.

## Первый запуск Git

Выполните в папке распакованного проекта:

```bash
cd ~/projects/parallel-practicum
git init -b main
read -r -p 'Имя для коммитов: ' git_name
read -r -p 'Email для коммитов: ' git_email
git config user.name "$git_name"
git config user.email "$git_email"
git status
git add .
git diff --cached --stat
git commit -m "Добавлен стенд и три лабораторные"
```

Здесь имя и email задаются только для этого проекта. Для открытой истории
можно использовать адрес noreply из GitHub Settings → Emails.
Перед commit `git diff --cached --stat` показывает, какие файлы попадут в историю.
`build/` и текущие `runs/` исключены через `.gitignore`.

Если проект уже клонирован из bundle или GitHub и `git status` работает,
повторно создавать первый коммит не нужно. Настройте только имя и email.

## Создать репозиторий через GitHub CLI

Один раз установите клиент и войдите в свой аккаунт:

```bash
sudo apt install -y gh
gh auth login --hostname github.com --git-protocol https --web
gh auth setup-git
```

Программа покажет адрес и код для входа. Откройте адрес в браузере Windows,
войдите в свой аккаунт и выполните предложенные шаги. Пароль или токен
в этот чат передавать не нужно.

После успешного входа, находясь в проекте:

```bash
gh repo create parallel-practicum --public --source=. --remote=origin --push
gh repo view --web
```

Если имя занято, используйте другое имя в `gh repo create`. Команда создаёт
открытый репозиторий: загруженные файлы сможет читать любой пользователь.
Разрешение на чтение не заменяет выбор лицензии своего кода. В проекте
сохранена лицензия doctest; отдельная лицензия авторского кода не назначена.

## Если репозиторий создан на сайте

Создайте пустой открытый репозиторий. Не добавляйте на сайте README,
лицензию или `.gitignore`: локальные файлы уже подготовлены.
Скопируйте HTTPS URL из страницы репозитория. После `gh auth login`
и `gh auth setup-git` выполните:

```bash
read -r -p 'URL пустого репозитория: ' repo_url
git remote add origin "$repo_url"
git push -u origin main
```

Если `origin` уже существует, сначала проверьте `git remote -v`.
Для осознанной замены адреса используйте `git remote set-url origin "$repo_url"`.
Не запускайте `gh repo create`, если репозиторий уже создан этим способом.

## Обычная работа

```bash
git status
git diff
bash ./lab check
git add src/poisson.cpp tests/test_labs.cpp
git commit -m "Уточнён критерий остановки"
git push
```

Добавляйте фактически изменённые файлы. `git add` готовит снимок,
`commit` сохраняет его локально, `push` отправляет коммиты на GitHub.
Получить обновления перед началом работы:

```bash
git pull --ff-only
```

Если есть несохранённые изменения, сначала разберите `git status` и сохраните
их коммитом. Не применяйте принудительную отправку ради устранения сообщения об ошибке.

## Изменения в отдельной ветке

```bash
git switch -c experiment/queue-size
# изменить код или сценарий, затем проверить
bash ./lab check
git add cases/network/batches.case
git commit -m "Добавлен размер очереди в эксперимент"
git push -u origin experiment/queue-size
```

Вернуться в основную ветку и включить готовое изменение:

```bash
git switch main
git pull --ff-only
git merge experiment/queue-size
bash ./lab check
git push
```

## Новый компьютер и просмотр истории

```bash
read -r -p 'URL репозитория: ' repo_url
git clone "$repo_url"
cd parallel-practicum
bash ./lab check
git log --oneline -8
```

В комплекте также есть `parallel-practicum.bundle`: автономная история,
созданная при подготовке проекта. Её можно клонировать без сети:

```bash
git clone /путь/к/parallel-practicum.bundle ~/projects/parallel-practicum
```

После такого клонирования `origin` указывает на bundle. Для отправки на
уже созданный GitHub замените адрес через `git remote set-url origin`.
Если репозитория ещё нет, сначала переименуйте локальный remote, затем
создайте новый репозиторий:

```bash
git remote rename origin source-bundle
gh repo create parallel-practicum --public --source=. --remote=origin --push
```

## Автоматические проверки

После push файл `.github/workflows/check.yml` запускает сборку и тесты
на GitHub в release и sanitize. Результат виден во вкладке Actions.
Полные эксперименты на скорость туда не включены: сервер GitHub и ваш
ноутбук имеют разные ресурсы. Численные результаты остаются в CSV опыта.

## Сохранить выбранные результаты

Текущие `runs/` не отправляются в Git автоматически. Для нужного опыта
скопируйте его в отдельный каталог примеров, проверьте метаданные и размер,
затем добавьте именно этот каталог. Большие файлы всех маршрутов обычно
не нужны в истории: достаточно сценария, итогового CSV и проверочной выборки.

Официальное описание команд: [gh repo create](https://cli.github.com/manual/gh_repo_create)
и [gh auth login](https://cli.github.com/manual/gh_auth_login).
