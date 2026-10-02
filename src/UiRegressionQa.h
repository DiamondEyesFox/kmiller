#pragma once
#include <QString>

// Dedicated QA process only: uses disposable fixtures/settings, real widgets,
// and bounded event-loop waits. No QtTest linkage required.
bool runUiRegressionQa(const QString &fixturePath);
