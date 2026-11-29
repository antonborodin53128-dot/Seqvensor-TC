#pragma once

#include "Text.h"

namespace tcstorage
{
    inline juce::File bootstrapDirectory()
    {
        return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("TC");
    }

    inline juce::File& activeDirectory()
    {
        static auto directory = bootstrapDirectory();
        return directory;
    }

    inline juce::File locationFile() { return bootstrapDirectory().getChildFile ("storage-location.xml"); }
    inline const juce::File& dataDirectory() { return activeDirectory(); }

    inline bool saveLocation (const juce::File& current, const juce::File& pending = {})
    {
        juce::XmlElement settings ("TC_STORAGE");
        settings.setAttribute ("current", current.getFullPathName());
        if (pending != juce::File())
            settings.setAttribute ("pending", pending.getFullPathName());
        return locationFile().replaceWithText (settings.toString());
    }

    inline bool containsLibrary (const juce::File& directory)
    {
        const auto session = juce::XmlDocument::parse (directory.getChildFile ("session.xml"));
        return session != nullptr && session->hasTagName ("TC_SESSION") && directory.getChildFile ("Projects").isDirectory();
    }

    inline bool overlaps (const juce::File& source, const juce::File& destination)
    {
        return destination.isAChildOf (source) || source.isAChildOf (destination);
    }

    inline bool ensureStructure (const juce::File& directory)
    {
        if (! directory.createDirectory().wasOk())
            return false;

        for (auto name : { "Projects", "Media", "PluginPresets", "ort" })
            if (! directory.getChildFile (name).createDirectory().wasOk())
                return false;
        return true;
    }

    inline juce::Result copyStore (const juce::File& source, const juce::File& destination)
    {
        const auto stage = destination.getNonexistentChildFile (".tc-migration", {});
        juce::Array<juce::File> staged;
        juce::Array<juce::File> installed;

        auto fail = [&] (const juce::String& message)
        {
            for (const auto& file : installed)
                file.moveFileTo (stage.getChildFile (file.getFileName()));
            stage.deleteRecursively();
            return juce::Result::fail (message);
        };
        if (! stage.createDirectory().wasOk())
            return juce::Result::fail ("Не удалось подготовить папку для переноса."_ru);

        for (auto name : { "Projects", "Media", "PluginPresets", "Sequences", "Playlists", "ort", "project.xml",
                           "session.xml", "audio.xml", "plugins.xml", "enabled-plugins.txt", "TC.settings", "window.txt",
                           "record-folder.txt", "analysis.txt", "analysis-cache.txt", "phone-key.txt", "log.txt" })
        {
            const auto from = source.getChildFile (name);
            if (! from.exists())
                continue;
            const auto to = destination.getChildFile (name);
            if (to.exists() && (! to.isDirectory() || to.getNumberOfChildFiles (juce::File::findFilesAndDirectories) != 0))
                return fail ("В выбранной папке уже есть файл или непустая папка "_ru + juce::String (name) + ".");
            const auto temporary = stage.getChildFile (name);
            if (! (from.isDirectory() ? from.copyDirectoryTo (temporary) : from.copyFileTo (temporary)))
                return fail ("Не удалось скопировать "_ru + juce::String (name) + ".");
            staged.add (temporary);
        }

        juce::Array<juce::File> projects;
        for (auto tree : { "Projects", "Sequences" })
            projects.addArray (stage.getChildFile (tree).findChildFiles (juce::File::findFiles, true, "*.xml"));
        if (auto legacy = stage.getChildFile ("project.xml"); legacy.existsAsFile())
            projects.add (legacy);
        for (const auto& file : projects)
            if (auto xml = juce::XmlDocument::parse (file); xml != nullptr && xml->hasTagName ("TC_PROJECT"))
            {
                bool changed = false;
                for (auto* track : xml->getChildWithTagNameIterator ("TRACK"))
                    for (auto* clip : track->getChildWithTagNameIterator ("CLIP"))
                    {
                        const auto path = clip->getStringAttribute ("file");
                        if (! juce::File::isAbsolutePath (path))
                            continue;
                        const juce::File oldAudio (path);
                        if (! oldAudio.isAChildOf (source))
                            continue;
                        const auto relative = oldAudio.getRelativePathFrom (source);
                        if (! stage.getChildFile (relative).existsAsFile())
                            continue;
                        clip->setAttribute ("file", destination.getChildFile (relative).getFullPathName());
                        changed = true;
                    }
                if (changed && ! file.replaceWithText (xml->toString()))
                    return fail ("Не удалось обновить ссылки на аудио."_ru);
            }

        for (const auto& file : staged)
        {
            const auto target = destination.getChildFile (file.getFileName());
            if (target.exists() && (! target.isDirectory() || target.getNumberOfChildFiles (juce::File::findFilesAndDirectories) != 0))
                return fail ("Папка назначения изменилась во время переноса."_ru);
            if (! file.moveFileTo (target))
                return fail ("Не удалось записать данные в выбранную папку."_ru);
            installed.add (target);
        }
        stage.deleteFile();
        return juce::Result::ok();
    }

    inline juce::String initialise()
    {
        auto& active = activeDirectory();
        const auto bootstrap = bootstrapDirectory();
        bootstrap.createDirectory();
        const auto settings = juce::XmlDocument::parse (locationFile());
        if (settings == nullptr)
        {
            ensureStructure (active);
            return {};
        }

        const auto currentPath = settings->getStringAttribute ("current");
        const auto pendingPath = settings->getStringAttribute ("pending");
        if (juce::File::isAbsolutePath (currentPath))
            active = juce::File (currentPath);
        if (! ensureStructure (active))
        {
            const auto unavailable = active.getFullPathName();
            active = bootstrap;
            ensureStructure (active);
            return "Папка данных First Bar недоступна: "_ru + unavailable + "\nВременно открыта исходная папка: "_ru + active.getFullPathName();
        }

        if (! juce::File::isAbsolutePath (pendingPath))
            return {};
        const juce::File destination (pendingPath);
        if (destination == active)
        {
            saveLocation (active);
            return {};
        }
        if (overlaps (active, destination) || ! destination.createDirectory().wasOk())
            return "Не удалось открыть выбранную папку хранения First Bar."_ru;

        if (! containsLibrary (destination))
            if (auto result = copyStore (active, destination); result.failed())
                return result.getErrorMessage();

        if (! ensureStructure (destination) || ! saveLocation (destination))
            return "Не удалось переключить папку данных First Bar."_ru;

        active = destination;
        return {};
    }
}
