#pragma once

#include <QString>

class SafeFileCreator {
public:
    enum class Error {
        None,
        InvalidName,
        DestinationUnavailable,
        AlreadyExists,
        CreateFailed,
    };

    struct Result {
        Error error = Error::None;
        QString path;
        QString message;
        bool success() const { return error == Error::None; }
    };

    static bool isValidFileNameComponent(const QString &name);
    static Result createEmptyFile(const QString &directoryPath, const QString &name);
};
