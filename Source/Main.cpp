#include "MainComponent.h"
#include "FirstBarMark.h"
#include "Russian.h"
#include "StoragePaths.h"

class FirstBarApplication : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override       { return JUCE_APPLICATION_NAME_STRING; }
    const juce::String getApplicationVersion() override    { return JUCE_APPLICATION_VERSION_STRING; }
    bool moreThanOneInstanceAllowed() override             { return false; }

    void initialise (const juce::String&) override
    {
        installRussianTranslations();
        const auto storageWarning = tcstorage::initialise();
        mainWindow = std::make_unique<MainWindow> (getApplicationName());
        if (storageWarning.isNotEmpty())
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Хранение данных"_ru, storageWarning);
    }

    void shutdown() override
    {
        mainWindow.reset();
    }

    void systemRequestedQuit() override
    {
        quit();
    }

    void anotherInstanceStarted (const juce::String&) override
    {
        if (mainWindow != nullptr)
            mainWindow->toFront (true);
    }

    class MainWindow : public juce::DocumentWindow
    {
    public:
        explicit MainWindow (juce::String name)
            : DocumentWindow (name, juce::Colour (0xff181b1f), DocumentWindow::allButtons)
        {
            setUsingNativeTitleBar (true);
            setContentOwned (new MainComponent(), true);
            setResizable (true, true);
            setResizeLimits (760, 420, 4000, 3000);

            const auto stateFile = getStateFile();
            if (stateFile.existsAsFile())
                restoreWindowStateFromString (stateFile.loadFileAsString());
            else
                centreWithSize (getWidth(), getHeight());

            const auto icon = firstbar::windowIcon();
            setIcon (icon);
            setVisible (true);
            if (auto* peer = getPeer())
                peer->setIcon (icon);
        }

        ~MainWindow() override
        {
            getStateFile().replaceWithText (getWindowStateAsString());
        }

        void closeButtonPressed() override
        {
            JUCEApplication::getInstance()->systemRequestedQuit();
        }

    private:
        static juce::File getStateFile()
        {
            return tcstorage::dataDirectory().getChildFile ("window.txt");
        }
    };

private:
    std::unique_ptr<MainWindow> mainWindow;
};

START_JUCE_APPLICATION (FirstBarApplication)
