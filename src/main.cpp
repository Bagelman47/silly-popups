 #include <Geode/Geode.hpp>
#include <Geode/modify/MenuLayer.hpp>
#include <Geode/modify/LevelInfoLayer.hpp>
#include <Geode/modify/GJGarageLayer.hpp>
#include <Geode/modify/CCTextureCache.hpp>

using namespace geode::prelude;

// ---------------------------------------------------------------------------
// Soggy Mod (capeling.soggy-mod) buttons: show a "you will now be sogged"
// dialogue first. When it closes (tap, Escape or Back), Soggy Mod's original
// callback runs, opening the soggy cat.
// ---------------------------------------------------------------------------
// Soggy Mod adds a button with this ID in GJGarageLayer::init (icon kit) and
// LevelInfoLayer::init (rope next to the garage button). Its callback is a
// lambda, so we take its target and selector and put our dialogue in front.
static constexpr auto SOGGY_MOD_ID = "capeling.soggy-mod";
static constexpr auto SOGGY_BUTTON_ID = "capeling.soggy-mod/soggy-button";

// The dialogue uses GD's character dialogue box (DialogLayer), the same box
// RobTop uses for characters like Sparky: portrait on the left, name and text
// beside it.
//
// Portraits work like RobTop's: each DialogObject has a portrait number and GD
// loads dialogIcon_<number>.png from the texture cache. While the soggy
// dialogue is open, any dialogIcon_ image GD asks for is answered with
// soggyDialogue.png. (A made-up portrait number doesn't work: GD falls
// back to one of its own portraits without asking for the file.)
static constexpr auto SOG_CHARACTER = "soggy";
static constexpr auto SOG_TEXT = "you will now be sogged";
static constexpr int SOG_PORTRAIT = 1;

// Number of soggy dialogues currently open (0 or 1 in practice).
static int s_sogDialoguesOpen = 0;

class $modify(SogTextureCache, CCTextureCache) {
	CCTexture2D* addImage(char const* path, bool skipSuffix) {
		if (s_sogDialoguesOpen > 0 && path &&
			std::string_view(path).find("dialogIcon_") != std::string_view::npos) {
			static bool logged = false;
			if (!logged) {
				logged = true;
				log::info("GD asked for {}; giving it soggyDialogue.png", path);
			}
			return CCTextureCache::addImage("soggyDialogue.png"_spr, skipSuffix);
		}
		return CCTextureCache::addImage(path, skipSuffix);
	}
};

// A blank node put inside each soggy dialogue. Its onExit runs when the
// dialogue leaves the screen, however GD closes it, and calls the callback
// on the next frame (not in the middle of GD removing the dialogue).
class SogCloseWatcher : public CCNode {
public:
	std::function<void()> m_onClosed;

	static SogCloseWatcher* create(std::function<void()> onClosed) {
		auto ret = new SogCloseWatcher();
		ret->init();
		ret->m_onClosed = std::move(onClosed);
		ret->autorelease();
		return ret;
	}

	void onExit() override {
		CCNode::onExit();
		if (!m_onClosed) return;
		auto callback = std::move(m_onClosed);
		m_onClosed = nullptr;
		Loader::get()->queueInMainThread(std::move(callback));
	}
};
// Shows the soggy dialogue. When it closes, however it's closed, runs Soggy
// Mod's original callback (opening the soggy cat).
//
// There's no cancel: GD's tap-to-close goes through the same function as
// Escape/Back (keyBackClicked), so the two can't be told apart.
static void showSogDialogue(
	Ref<CCObject> target, SEL_MenuHandler selector,
	Ref<CCMenuItemSpriteExtra> button
) {
	s_sogDialoguesOpen++;

	auto object = DialogObject::create(
		SOG_CHARACTER, SOG_TEXT, SOG_PORTRAIT, 1.f, false, { 255, 255, 255 }
	);
	auto dialog = DialogLayer::createDialogLayer(object, nullptr, 2);

	dialog->addChild(SogCloseWatcher::create(
		[target, selector, button]() {
			s_sogDialoguesOpen = std::max(0, s_sogDialoguesOpen - 1);
			log::info("Soggy dialogue closed; opening the soggy cat");
			if (!target || !selector) return;
			(target.data()->*selector)(button.data());
		}
	));

	dialog->addToMainScene();
	dialog->animateInRandomSide();
}

static void addSogConfirm(CCNode* root) {
	auto button = typeinfo_cast<CCMenuItemSpriteExtra*>(
		root->getChildByIDRecursive(SOGGY_BUTTON_ID)
	);
	if (!button) return;

	// Keep Soggy Mod's callback object alive. assignCallback below replaces
	// the "lambda-callback" user object that was holding it.
	Ref<CCObject> originalTarget = button->m_pListener;
	SEL_MenuHandler originalSelector = button->m_pfnSelector;
	if (!originalTarget || !originalSelector) return;

	CCMenuItemExt::assignCallback<CCMenuItemSpriteExtra>(
		button,
		[originalTarget, originalSelector](CCMenuItemSpriteExtra* sender) {
			showSogDialogue(originalTarget, originalSelector, sender);
		}
	);
}

class $modify(SogGJGarageLayer, GJGarageLayer) {
	// Run outside Soggy Mod's hook so its button already exists once the
	// original init returns.
	static void onModify(auto& self) {
		(void)self.setHookPriorityBefore("GJGarageLayer::init", SOGGY_MOD_ID);
	}

	bool init() {
		if (!GJGarageLayer::init()) return false;
		addSogConfirm(this);
		return true;
	}
};

// ---------------------------------------------------------------------------
// Main menu exit button: instead of GD's "Quit Game?" popup, ask "Aren't you
// forgetting something important?". Yes keeps the game open, No quits.
// ---------------------------------------------------------------------------
// Escape/Back on the main menu also goes through onQuit, so both are covered.
//
// This flag stops a second popup from opening while one is already showing
// (for example, if the button is triggered twice).
static bool s_popupOpen = false;

class $modify(ForgottenMenuLayer, MenuLayer) {
	void onQuit(CCObject* sender) {
		if (s_popupOpen) return;
		s_popupOpen = true;

		// Stop all other music, then play glaceir.mp3 on the music channel so
		// it follows the music volume. It loops until the popup is closed.
		auto audio = FMODAudioEngine::sharedEngine();
		audio->stopAllMusic(true);
		audio->playMusic("glaceir.mp3"_spr, true, 0.f, 0);

		createQuickPopup(
			"Error Code: 0xFF",
			"Aren't you forgetting something important?",
			"Yes",
			"No",
			// Runs when the popup closes. no is true only for the No button;
			// Yes and Escape both keep the game open.
			[](FLAlertLayer*, bool no) {
				s_popupOpen = false;

				if (no) {
					// Save and close the game.
					game::exit(true);
					return;
				}

				// Stop glaceir.mp3 and bring the menu music back.
				FMODAudioEngine::sharedEngine()->stopAllMusic(true);
				GameManager::sharedState()->fadeInMenuMusic();
			}
		);
	}
};

// ---------------------------------------------------------------------------
// Level confirmations: pressing Play on one of these levels asks for
// confirmation first. Yes plays the level, No (or Escape) cancels.
// ---------------------------------------------------------------------------
struct LevelConfirm {
	int levelID;
	char const* title;
	char const* text;
	// If true, text is ignored and built from your best % on the level.
	bool bestPercent = false;
};

static constexpr LevelConfirm LEVEL_CONFIRMS[] = {
	// "Jazzy Juice" by Twandash
	{ 89954564, "Kingsammelot",
		"are u sure you wanna get jazzy juice for me i don't really want any rn" },
	// "Mountain King" by Funny Game
	{ 39387387, "idk lmfao",
		"bro this level is free are you sure you wanna play it?" },
	// "Bloodbath" by Riot
	{ 10565740, "idk lmfao", "", true },
	// "GRIEF" by IcEDCave
	{ 149992717, "idk lmfao",
		"are you sure you wanna play this cause you wouldn't beat this not even in a million years"},
	// "Society" by Neomarbilan
	{ 127323087, "idk lmfao",
		"do you actually think you are beating ts vro"},
	// "Artemis 13" by mvngo
	{ 148598469, "idk lmfao",
		"do you actually think you are beating a top 2"},
	// "Slaughterhouse" by IcEDCave
	{ 27690100, "idk lmfao", "", true },
	// "Amethyst" by iMist
	{ 119550490, "idk lmfao",
		"are you sure you wanna play this because there is no way you are beating a top 5"},
};

static LevelConfirm const* findLevelConfirm(int levelID) {
	for (auto const& confirm : LEVEL_CONFIRMS) {
		if (confirm.levelID == levelID) return &confirm;
	}
	return nullptr;
}

class $modify(ConfirmLevelInfoLayer, LevelInfoLayer) {
	struct Fields {
		// Set while the Yes button replays onPlay, so the popup is skipped.
		bool m_confirmed = false;
	};

	// Run outside Soggy Mod's hook so its rope button already exists once the
	// original init returns. (The rope is only there if Soggy Mod's
	// "garageRope" setting is on; otherwise addSogConfirm does nothing.)
	static void onModify(auto& self) {
		(void)self.setHookPriorityBefore("LevelInfoLayer::init", SOGGY_MOD_ID);
	}

	bool init(GJGameLevel* level, bool challenge) {
		if (!LevelInfoLayer::init(level, challenge)) return false;
		addSogConfirm(this);
		return true;
	}

	void onPlay(CCObject* sender) {
		auto confirm = m_level ? findLevelConfirm(m_level->m_levelID.value()) : nullptr;
		if (m_fields->m_confirmed || !confirm) {
			LevelInfoLayer::onPlay(sender);
			return;
		}

		// Keep the layer and button alive until the popup is answered.
		Ref<LevelInfoLayer> self = this;
		Ref<CCObject> button = sender;

		std::string text = confirm->text;
		if (confirm->bestPercent) {
			int best = m_level->m_normalPercent.value();
			text = best >= 100
				? "are you sure you wanna play this level because it's pretty hard"
				: fmt::format("are you sure you wanna play this level because you can't even get past {}% in this level", best);
		}

		createQuickPopup(
			confirm->title,
			text,
			"No",
			"Yes",
			// Runs when the popup closes. yes is true only for the Yes button;
			// No and Escape both cancel.
			[self, button](FLAlertLayer*, bool yes) {
				if (!yes) return;

				auto layer = static_cast<ConfirmLevelInfoLayer*>(self.data());
				layer->m_fields->m_confirmed = true;
				layer->onPlay(button);
				layer->m_fields->m_confirmed = false;
			}
		);
	}
};
