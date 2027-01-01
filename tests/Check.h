#pragma once

#include <QPointF>
#include <QWidget>
#include <QEvent>

#define CHECK(x) check((x), #x, __LINE__)
void check(bool ok, const char* what, int line);
bool near(QPointF a, QPointF b, double by = 0.01);
void wait(int ms);
void mouse(QWidget* w, QEvent::Type t, QPointF at, Qt::MouseButton b = Qt::LeftButton, Qt::KeyboardModifiers m = {});
void drag(QWidget* w, QPointF from, QPointF to, Qt::KeyboardModifiers m = {});

// SoundChecks.cpp, CharacterChecks.cpp
void sound(const QString& dir, const QString& shots);
void character(const QString& dir, const QString& shots);
void cartoon(const QString& dir, const QString& shots); // CartoonChecks.cpp
void turning(const QString& dir, const QString& shots); // TurnChecks.cpp
void lessons(const QString& shots); // LessonChecks.cpp
