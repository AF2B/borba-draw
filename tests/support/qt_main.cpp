// Test entry point for suites that need a Qt application: fonts, painting and widgets.
#include <QApplication>

#include <catch2/catch_session.hpp>

int main(int argc, char** argv) {
    const QApplication application{argc, argv};
    return Catch::Session().run(argc, argv);
}
