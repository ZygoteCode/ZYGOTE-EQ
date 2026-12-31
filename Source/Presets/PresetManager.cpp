#include "Presets/PresetManager.h"

#include "DSP/Dynamics/GainLaw.h"
#include "Parameters/LegacyState.h"

#if __has_include(<ZygoteEqFactoryPresets.h>)
 #include <ZygoteEqFactoryPresets.h>
 #define ZYGOTE_EQ_HAS_FACTORY_PRESETS 1
#else
 #define ZYGOTE_EQ_HAS_FACTORY_PRESETS 0
#endif

namespace zygote::eq::presets
{
namespace
{
    constexpr const char* kPresetNameProperty = "presetName";

    bool isUserFile (const juce::File& f) { return f.hasFileExtension ("json") && ! f.getFileName().startsWithChar ('.'); }

    juce::String sanitiseFileName (const juce::String& name)
    {
        return juce::File::createLegalFileName (name.trim()).replaceCharacter (' ', '_');
    }

    juce::File& rootOverride()
    {
        static juce::File folder;
        return folder;
    }
} // namespace

PresetManager::PresetManager (juce::AudioProcessorValueTreeState& s, params::BandModel& m) : state (s), model (m)
{
    loadFactoryPresets();
    loadFavourites();
    refresh();
}

void PresetManager::setRootDirectoryOverride (const juce::File& folder)
{
    rootOverride() = folder;
}

juce::File PresetManager::getRootDirectory()
{
    if (rootOverride() != juce::File())
        return rootOverride();
    return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("ZYGOTE EQ");
}

juce::File PresetManager::getUserPresetDirectory()
{
    return getRootDirectory().getChildFile ("Presets").getChildFile ("User");
}

//==================================================================================================
namespace
{
    /** The parameters a preset can set besides its bands. */
    const juce::StringArray& curveParameters()
    {
        static const juce::StringArray ids { params::id::model, params::id::scale, params::id::inputGain, params::id::outputGain, params::id::character, params::id::drive };
        return ids;
    }
} // namespace

juce::var PresetManager::bandToJson (const dsp::BandSettings& b)
{
    auto* o = new juce::DynamicObject();
    auto round = [] (double v, double step) { return std::round (v / step) * step; };
    const dsp::BandSettings d;
    o->setProperty ("shape", params::shapeChoices()[static_cast<int> (b.shape)]);
    o->setProperty ("frequency", round (b.frequency, 0.01));
    if (dsp::shapeHasGain (b.shape))
        o->setProperty ("gain", round (b.gainDb, 0.001));
    o->setProperty ("q", round (b.q, 0.0001));
    if (b.slope != d.slope)
        o->setProperty ("slope", b.slope);
    if (b.placement != d.placement)
        o->setProperty ("placement", params::placementChoices()[static_cast<int> (b.placement)]);
    if (! b.on)
        o->setProperty ("on", false);
    if (b.rangeDb != 0.0)
    {
        o->setProperty ("range", round (b.rangeDb, 0.001));
        o->setProperty ("detection", params::detectionChoices()[static_cast<int> (b.detection)]);
        if (b.detection != dsp::BandDetection::Auto)
            o->setProperty ("threshold", round (b.thresholdDb, 0.01));
        const bool ownTimes = std::abs (b.attackMs - d.attackMs) > 0.01 || std::abs (b.releaseMs - d.releaseMs) > 0.1;
        if (b.classic || ! b.autoTime || ownTimes)
        {
            o->setProperty ("attack", round (b.attackMs, 0.01));
            o->setProperty ("release", round (b.releaseMs, 0.1));
            if (! b.classic && b.autoTime)
                o->setProperty ("times", "auto"); // the two times wait for the day they are wanted
        }
        if (b.sidechain)
            o->setProperty ("sidechain", true);
        if (! b.classic) // without "engine": the dynamics of 0.7.0
        {
            o->setProperty ("engine", 2);
            if (b.autoTime && b.speed != d.speed)
                o->setProperty ("speed", round (b.speed, 0.001));
            if (b.steepness != d.steepness)
                o->setProperty ("ratio", round (b.steepness, 0.001));
            if (b.detection == dsp::BandDetection::Auto && b.offsetDb != 0.0)
                o->setProperty ("offset", round (b.offsetDb, 0.01));
            if (b.freeDetection)
            {
                o->setProperty ("detectFrom", round (b.detectLowHz, 0.1));
                o->setProperty ("detectTo", round (b.detectHighHz, 0.1));
            }
            if (b.spectral != dsp::BandSpectral::Off)
                o->setProperty ("spectral", params::spectralChoices()[static_cast<int> (b.spectral)]);
        }
    }
    return juce::var (o);
}

dsp::BandSettings PresetManager::bandFromJson (const juce::var& v)
{
    dsp::BandSettings b;
    b.used = true;
    auto number = [&v] (const char* key, double fallback, double lo, double hi) {
        const auto x = v[key];
        const double n = x.isVoid() || x.isString() ? fallback : (double) x;
        return juce::jlimit (lo, hi, std::isfinite (n) ? n : fallback);
    };
    auto choice = [&v] (const char* key, const juce::StringArray& names) { return juce::jmax (0, names.indexOf (v[key].toString(), true)); };
    b.shape = static_cast<dsp::BandShape> (choice ("shape", params::shapeChoices()));
    b.on = v["on"].isVoid() || (bool) v["on"];
    b.frequency = number ("frequency", b.frequency, dsp::kMinBandHz, dsp::kMaxBandHz);
    b.gainDb = number ("gain", 0.0, -dsp::kMaxBandGainDb, dsp::kMaxBandGainDb);
    b.q = number ("q", b.q, dsp::kMinBandQ, dsp::maxQFor (b.shape));
    b.slope = dsp::effectiveSlope (b.shape, juce::roundToInt (number ("slope", b.slope, 6.0, dsp::kMaxSlope)));
    b.placement = static_cast<dsp::StereoMode> (choice ("placement", params::placementChoices()));
    b.rangeDb = number ("range", 0.0, -dsp::kMaxBandGainDb, dsp::kMaxBandGainDb);
    b.detection = static_cast<dsp::BandDetection> (choice ("detection", params::detectionChoices()));
    b.thresholdDb = number ("threshold", b.thresholdDb, -90.0, 24.0);
    b.attackMs = number ("attack", b.attackMs, 0.5, 200.0);
    b.releaseMs = number ("release", b.releaseMs, 5.0, 3000.0);
    b.sidechain = (bool) v["sidechain"];
    if (b.rangeDb == 0.0)
        return b;
    b.classic = number ("engine", 1.0, 1.0, 9.0) < 1.5; // written by 0.7.0
    b.autoTime = ! b.classic && (v["times"].toString() == "auto" || (v["attack"].isVoid() && v["release"].isVoid()));
    b.speed = number ("speed", b.speed, 0.125, 8.0);
    b.steepness = number ("ratio", b.steepness, dsp::dynamics::kMinSlope, dsp::dynamics::kMaxSlope);
    b.offsetDb = number ("offset", 0.0, -24.0, 24.0);
    b.freeDetection = ! v["detectFrom"].isVoid();
    b.detectLowHz = number ("detectFrom", b.detectLowHz, dsp::kMinBandHz, dsp::kMaxBandHz);
    b.detectHighHz = number ("detectTo", b.detectHighHz, dsp::kMinBandHz, dsp::kMaxBandHz);
    b.spectral = static_cast<dsp::BandSpectral> (choice ("spectral", params::spectralChoices()));
    return b;
}

juce::Result PresetManager::parse (const juce::String& text, PresetInfo& info, PresetContent& content)
{
    juce::var root;
    const auto result = juce::JSON::parse (text, root);
    if (result.failed())
        return juce::Result::fail ("invalid JSON: " + result.getErrorMessage());
    if (! root.isObject())
        return juce::Result::fail ("the preset is not a JSON object");
    if (root["schema"].toString() != kSchemaName)
        return juce::Result::fail ("not a ZYGOTE EQ preset");
    const int version = (int) root["schemaVersion"];
    if (version > kSchemaVersion)
        return juce::Result::fail ("preset written by a newer version of ZYGOTE EQ");
    if (root["name"].toString().trim().isEmpty())
        return juce::Result::fail ("the preset has no name");

    content = {};
    const auto parameters = root["parameters"];
    if (version >= 2)
    {
        const auto* bands = root["bands"].getArray();
        if (bands == nullptr)
            return juce::Result::fail ("the preset has no list of bands");
        if (bands->size() > dsp::kNumBands)
            return juce::Result::fail ("the preset has more than " + juce::String (dsp::kNumBands) + " bands");
        for (const auto& b : *bands)
        {
            if (! b.isObject())
                return juce::Result::fail ("a band of the preset is not an object");
            content.bands.push_back (bandFromJson (b));
        }
        for (const auto& pid : curveParameters())
            if (! parameters[juce::Identifier (pid)].isVoid())
                content.parameters.set (pid, parameters[juce::Identifier (pid)]);
    }
    else
    {
        if (! parameters.isObject())
            return juce::Result::fail ("the preset has no parameters object");
        auto read = [&parameters] (const juce::String& pid) { return parameters[juce::Identifier (pid)]; };
        content.bands = dsp::legacy::importBands (params::readLegacySettings (read));
        const auto g = params::readLegacyGlobals (read);
        content.parameters.set (params::id::inputGain, g.inputGainDb);
        content.parameters.set (params::id::outputGain, g.outputGainDb);
        content.parameters.set (params::id::character, g.character);
        content.parameters.set (params::id::drive, g.driveDb);
    }

    info.name           = root["name"].toString().trim();
    info.category       = root["category"].toString().trim();
    info.description    = root["description"].toString();
    info.useCase        = root["useCase"].toString();
    info.sourceType     = root["sourceType"].toString();
    info.expectedResult = root["expectedResult"].toString();
    info.warnings       = root["warnings"].toString();
    if (info.category.isEmpty())
        info.category = "User";
    return juce::Result::ok();
}

void PresetManager::loadFactoryPresets()
{
    factory.clear();
#if ZYGOTE_EQ_HAS_FACTORY_PRESETS
    for (int i = 0; i < ZygoteEqFactoryPresets::namedResourceListSize; ++i)
    {
        int size = 0;
        const char* data = ZygoteEqFactoryPresets::getNamedResource (ZygoteEqFactoryPresets::namedResourceList[i], size);
        if (data == nullptr || size <= 0)
            continue;
        PresetInfo info;
        PresetContent content;
        info.json = juce::String::fromUTF8 (data, size);
        if (parse (info.json, info, content).failed())
        {
            jassertfalse; // factory presets are validated by the test suite
            continue;
        }
        info.factory = true;
        info.key = "factory:" + info.name;
        factory.push_back (std::move (info));
    }
    std::stable_sort (factory.begin(), factory.end(), [] (const PresetInfo& a, const PresetInfo& b) {
        return a.category != b.category ? a.category < b.category : a.name < b.name;
    });
#endif
}

void PresetManager::refresh()
{
    presets = factory;
    const auto dir = getUserPresetDirectory();
    if (dir.isDirectory())
    {
        auto files = dir.findChildFiles (juce::File::findFiles, false, "*.json");
        files.sort();
        for (const auto& f : files)
        {
            if (! isUserFile (f))
                continue;
            PresetInfo info;
            PresetContent content;
            if (parse (f.loadFileAsString(), info, content).failed())
                continue; // unreadable user files are skipped, never deleted
            info.factory = false;
            info.file = f;
            info.key = "user:" + f.getFileName();
            presets.push_back (std::move (info));
        }
    }
}

//==================================================================================================
juce::Result PresetManager::applyJson (const juce::String& text, const juce::String& displayName, bool asStep)
{
    PresetInfo info;
    PresetContent content;
    const auto result = parse (text, info, content);
    if (result.failed())
        return result;

    // Everything a curve consists of is set: values missing from the file revert to defaults, so a preset always
    // produces the same sound regardless of the previous state. Session settings (bypass, phase mode, FIR length,
    // gain compensation) are never touched.
    if (asStep)
        model.closeUndoStep ({});
    for (const auto& pid : curveParameters())
    {
        auto* p = state.getParameter (pid);
        const auto* value = content.parameters.getVarPointer (pid);
        double natural = (double) p->convertFrom0to1 (p->getDefaultValue());
        if (value != nullptr)
        {
            if (auto* choice = dynamic_cast<juce::AudioParameterChoice*> (p); choice != nullptr && value->isString())
            {
                const int index = choice->choices.indexOf (value->toString(), true);
                natural = index >= 0 ? (double) index : natural;
            }
            else if (std::isfinite ((double) *value))
                natural = (double) *value;
        }
        model.changeGlobal (pid.toRawUTF8(), natural);
    }
    model.replaceAll (content.bands);
    setCurrentName (displayName.isNotEmpty() ? displayName : info.name);
    if (asStep)
        model.closeUndoStep ("Preset: " + getCurrentName());
    return juce::Result::ok();
}

bool PresetManager::load (int index, bool asStep)
{
    if (index < 0 || index >= (int) presets.size())
        return false;
    const auto& p = presets[(size_t) index];
    const auto text = p.factory ? p.json : p.file.loadFileAsString();
    return applyJson (text, p.name, asStep).wasOk();
}

bool PresetManager::loadNext (int direction)
{
    if (presets.empty())
        return false;
    const int n = (int) presets.size();
    const int current = getCurrentIndex();
    const int next = current < 0 ? (direction > 0 ? 0 : n - 1) : ((current + direction) % n + n) % n;
    return load (next);
}

int PresetManager::getCurrentIndex() const
{
    const auto name = getCurrentName();
    for (size_t i = 0; i < presets.size(); ++i)
        if (presets[i].name == name)
            return (int) i;
    return -1;
}

juce::String PresetManager::getCurrentName() const
{
    return state.state.getProperty (kPresetNameProperty).toString();
}

void PresetManager::setCurrentName (const juce::String& name)
{
    state.state.setProperty (kPresetNameProperty, name, nullptr);
}

//==================================================================================================
juce::String PresetManager::captureCurrent (const juce::String& name, const juce::String& category,
                                            const juce::String& description) const
{
    juce::Array<juce::var> bands;
    for (int b = 0; b < dsp::kNumBands; ++b)
        if (const auto band = model.get (b); band.used)
            bands.add (bandToJson (band));
    auto* parameters = new juce::DynamicObject();
    for (const auto& pid : curveParameters())
    {
        auto* p = state.getParameter (pid);
        if (auto* choice = dynamic_cast<juce::AudioParameterChoice*> (p))
            parameters->setProperty (pid, choice->getCurrentChoiceName());
        else
            parameters->setProperty (pid, std::round ((double) p->convertFrom0to1 (p->getValue()) * 1000.0) / 1000.0);
    }
    auto* root = new juce::DynamicObject();
    root->setProperty ("schema", kSchemaName);
    root->setProperty ("schemaVersion", kSchemaVersion);
    root->setProperty ("name", name);
    root->setProperty ("category", category.isNotEmpty() ? category : juce::String ("User"));
    root->setProperty ("description", description);
    root->setProperty ("useCase", "");
    root->setProperty ("sourceType", "");
    root->setProperty ("expectedResult", "");
    root->setProperty ("warnings", "");
    root->setProperty ("author", "User");
    root->setProperty ("version", "1.0.0");
    root->setProperty ("bands", bands);
    root->setProperty ("parameters", juce::var (parameters));
    return juce::JSON::toString (juce::var (root), false);
}

juce::Result PresetManager::saveUser (const juce::String& name, const juce::String& category, const juce::String& description)
{
    if (name.trim().isEmpty())
        return juce::Result::fail ("Please enter a preset name.");
    const auto dir = getUserPresetDirectory();
    if (! dir.isDirectory() && ! dir.createDirectory())
        return juce::Result::fail ("Cannot create " + dir.getFullPathName());
    const auto file = dir.getChildFile (sanitiseFileName (name) + ".json");
    if (! file.replaceWithText (captureCurrent (name.trim(), category, description)))
        return juce::Result::fail ("Cannot write " + file.getFullPathName());
    refresh();
    setCurrentName (name.trim());
    return juce::Result::ok();
}

juce::Result PresetManager::renameUser (int index, const juce::String& newName)
{
    if (index < 0 || index >= (int) presets.size() || presets[(size_t) index].factory)
        return juce::Result::fail ("Only user presets can be renamed.");
    if (newName.trim().isEmpty())
        return juce::Result::fail ("Please enter a preset name.");
    const auto& p = presets[(size_t) index];
    juce::var root;
    if (juce::JSON::parse (p.file.loadFileAsString(), root).failed() || ! root.isObject())
        return juce::Result::fail ("The preset file cannot be read.");
    root.getDynamicObject()->setProperty ("name", newName.trim());
    const auto target = p.file.getSiblingFile (sanitiseFileName (newName) + ".json");
    if (target != p.file && target.exists())
        return juce::Result::fail ("A preset with this name already exists.");
    if (! target.replaceWithText (juce::JSON::toString (root, false)))
        return juce::Result::fail ("Cannot write " + target.getFullPathName());
    if (target != p.file)
        p.file.deleteFile();
    const bool wasCurrent = getCurrentName() == p.name;
    const int favouriteIndex = favourites.indexOf (p.key);
    if (favouriteIndex >= 0)
    {
        favourites.set (favouriteIndex, "user:" + target.getFileName());
        saveFavourites();
    }
    refresh();
    if (wasCurrent)
        setCurrentName (newName.trim());
    return juce::Result::ok();
}

juce::Result PresetManager::duplicate (int index)
{
    if (index < 0 || index >= (int) presets.size())
        return juce::Result::fail ("No preset selected.");
    const auto& p = presets[(size_t) index];
    juce::var root;
    if (juce::JSON::parse (p.factory ? p.json : p.file.loadFileAsString(), root).failed() || ! root.isObject())
        return juce::Result::fail ("The preset cannot be read.");
    const auto dir = getUserPresetDirectory();
    if (! dir.isDirectory() && ! dir.createDirectory())
        return juce::Result::fail ("Cannot create " + dir.getFullPathName());
    juce::String name = p.name + " (copy)";
    for (int n = 2; dir.getChildFile (sanitiseFileName (name) + ".json").exists(); ++n)
        name = p.name + " (copy " + juce::String (n) + ")";
    root.getDynamicObject()->setProperty ("name", name);
    root.getDynamicObject()->setProperty ("author", "User");
    if (! dir.getChildFile (sanitiseFileName (name) + ".json").replaceWithText (juce::JSON::toString (root, false)))
        return juce::Result::fail ("Cannot write the copy.");
    refresh();
    return juce::Result::ok();
}

juce::Result PresetManager::deleteUser (int index)
{
    if (index < 0 || index >= (int) presets.size() || presets[(size_t) index].factory)
        return juce::Result::fail ("Factory presets cannot be deleted.");
    const auto p = presets[(size_t) index];
    // Moved to the recycle bin where the platform supports it, so a deletion can be undone
    // (with a test folder override the file is removed directly).
    const bool useTrash = rootOverride() == juce::File();
    if (! (useTrash && p.file.moveToTrash()) && ! p.file.deleteFile())
        return juce::Result::fail ("Cannot delete " + p.file.getFullPathName());
    favourites.removeString (p.key);
    saveFavourites();
    refresh();
    return juce::Result::ok();
}

//==================================================================================================
void PresetManager::loadFavourites()
{
    favourites.clear();
    const auto f = getRootDirectory().getChildFile ("favorites.json");
    juce::var v;
    if (f.existsAsFile() && juce::JSON::parse (f.loadFileAsString(), v).wasOk() && v.isArray())
        for (const auto& item : *v.getArray())
            favourites.addIfNotAlreadyThere (item.toString());
}

void PresetManager::saveFavourites() const
{
    const auto root = getRootDirectory();
    if (! root.isDirectory() && ! root.createDirectory())
        return;
    juce::Array<juce::var> list;
    for (const auto& k : favourites)
        list.add (k);
    root.getChildFile ("favorites.json").replaceWithText (juce::JSON::toString (juce::var (list), false));
}

void PresetManager::toggleFavourite (int index)
{
    if (index < 0 || index >= (int) presets.size())
        return;
    const auto& key = presets[(size_t) index].key;
    if (favourites.contains (key))
        favourites.removeString (key);
    else
        favourites.add (key);
    saveFavourites();
}

bool PresetManager::isFavourite (int index) const
{
    return index >= 0 && index < (int) presets.size() && favourites.contains (presets[(size_t) index].key);
}

} // namespace zygote::eq::presets
