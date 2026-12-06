"""Run with python Web/app.py, python -m Web.app, or the root launcher."""
if __package__:
    from .floodwatch import create_app
else:
    from floodwatch import create_app

app = create_app()


def main():
    app.run(host=app.config["HOST"], port=app.config["PORT"], debug=False)


if __name__ == "__main__":
    main()
