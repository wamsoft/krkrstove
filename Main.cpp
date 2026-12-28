// krkrstove : STOVE PC SDK 3.x (新 C API / BaseSDK.dll) 用 吉里吉里Z プラグイン
//
// SDK 3.x は 64bit 版しか無いので、このプラグインも 64bit 専用。
// SDK 2.x (StovePCSDK.dll) には対応しない。

#include <windows.h>
#include "tp_stub.h"
#include "ncbind.hpp"
#include <string>
#include <vector>
#include <memory>
#include <functional>

#include "stove_api.h"
#include "base_guard.h"


#include "resource.h"

// 自身の DLL の HINSTANCE
EXTERN_C IMAGE_DOS_HEADER __ImageBase;
static inline HINSTANCE GetSelfHINSTANCE() { return reinterpret_cast<HINSTANCE>(&__ImageBase); }

// リソースから文字列取得
static std::wstring getResourceKey(int id) {
	WCHAR text[1024] = {0};
	int len = ::LoadStringW(GetSelfHINSTANCE(), id, text, 1024);
	return std::wstring(text, len > 0 ? len : 0);
}

static ttstr toTtstr(const wchar_t *w) {
	return w ? ttstr(w) : ttstr(TJS_W(""));
}

static void getStringValue(const tTJSVariant &var, const tjs_char *key, std::wstring &out) {
	ncbPropAccessor obj(var.AsObjectNoAddRef());
	if (obj.HasValue(key)) out = obj.getStrValue(key).c_str();
}
static void getIntValue(const tTJSVariant &var, const tjs_char *key, int &out) {
	ncbPropAccessor obj(var.AsObjectNoAddRef());
	if (obj.HasValue(key)) out = (int)obj.getIntValue(key, (tTVInteger)out);
}

// ---------------------------------------------------------
// TJS 辞書 / 配列の組み立て
// ---------------------------------------------------------

class DictBuilder {
	iTJSDispatch2 *dict;
public:
	DictBuilder() : dict(TJSCreateDictionaryObject()) {}
	~DictBuilder() { if (dict) dict->Release(); }
	DictBuilder(const DictBuilder&) = delete;
	DictBuilder& operator=(const DictBuilder&) = delete;
	DictBuilder& set(const tjs_char *name, tTJSVariant v) {
		if (dict) dict->PropSet(TJS_MEMBERENSURE, name, NULL, &v, dict);
		return *this;
	}
	DictBuilder& setStr(const tjs_char *name, const wchar_t *v) { return set(name, tTJSVariant(toTtstr(v))); }
	DictBuilder& setInt(const tjs_char *name, tTVInteger v)     { return set(name, tTJSVariant(v)); }
	tTJSVariant get() const { return tTJSVariant(dict, dict); }
};

class ArrayBuilder {
	iTJSDispatch2 *arr;
	tjs_int count;
public:
	ArrayBuilder() : arr(TJSCreateArrayObject()), count(0) {}
	~ArrayBuilder() { if (arr) arr->Release(); }
	ArrayBuilder(const ArrayBuilder&) = delete;
	ArrayBuilder& operator=(const ArrayBuilder&) = delete;
	void add(tTJSVariant v) { if (arr) arr->PropSetByNum(TJS_MEMBERENSURE, count++, &v, arr); }
	tTJSVariant get() const { return tTJSVariant(arr, arr); }
};

// ---------------------------------------------------------
// リクエスト 1 件分 (SDK の userData として渡す)
// ---------------------------------------------------------

struct Request {
	tTJSVariant callback; //< TJS 側コールバック
	const tjs_char *name; //< エラー表示用の API 名
	unsigned generation;  //< 発行時の世代 (uninit をまたいだ結果を捨てるため)
};

// ---------------------------------------------------------
// Stove プラグイン本体
// ---------------------------------------------------------

class Stove : public tTVPContinuousEventCallbackIntf {
public:
	enum InitState {
		INIT_NONE     = 0,
		INIT_PENDING  = 1,
		INIT_FAIL     = 2,
		INIT_COMPLETE = 3,
		INIT_RESTART  = 4, //< ランチャ経由で起動し直される。すぐ終了すること
	};

	// -------------------- 初期化 --------------------

	static bool init(tTJSVariant config, tTJSVariant cb) {
		if (state == INIT_PENDING || state == INIT_COMPLETE || state == INIT_RESTART) return false;
		if (!instance) instance = new Stove();
		return instance->startInit(config, cb);
	}

	static void uninit() {
		Stove *self = instance;
		instance = nullptr;
		++generation; // 以後に届く古い結果は捨てる
		delete self;
		state = INIT_NONE;
	}

	static int getInitState() { return state; }
	static ttstr getGameId()  { return instance ? ttstr(instance->gameId.c_str()) : ttstr(TJS_W("")); }
	static ttstr getSdkVersion() {
		wchar_t buf[128] = {0};
		StoveResultGuard r(Stove_GetVersion(buf, 127));
		return r ? ttstr(buf) : ttstr(TJS_W(""));
	}

	// -------------------- 各種要求 --------------------

	static bool requestOwnership(tTJSVariant cb) {
		return submit(TJS_W("requestOwnership"), cb, [](Request *r) {
			Stove_FetchOwnerships(nullptr, &Stove::OnOwnership, r);
			return true;
		});
	}

	static bool requestStat(ttstr statId, tTJSVariant cb) {
		std::wstring id(statId.c_str());
		return submit(TJS_W("requestStat"), cb, [id](Request *r) {
			auto p = StoveMakeParam<IStoveFetchStatParam>();
			if (!p.IsValid()) return false;
			p->SetStatsId(id.c_str());
			Stove_FetchStat(p.Get(), &Stove::OnStat, r);
			return true;
		});
	}

	static bool setStat(ttstr statId, tTVInteger value, tTJSVariant cb) {
		std::wstring id(statId.c_str());
		return submit(TJS_W("setStat"), cb, [id, value](Request *r) {
			auto p = StoveMakeParam<IStoveSetStatParam>();
			if (!p.IsValid()) return false;
			p->SetStatsId(id.c_str());
			p->SetStatValue((int32_t)value);
			Stove_SetStat(p.Get(), &Stove::OnSetStat, r);
			return true;
		});
	}

	static bool requestAchievement(ttstr achievementId, tTJSVariant cb) {
		std::wstring id(achievementId.c_str());
		return submit(TJS_W("requestAchievement"), cb, [id](Request *r) {
			auto p = StoveMakeParam<IStoveFetchAchievementParam>();
			if (!p.IsValid()) return false;
			p->SetAchievementId(id.c_str());
			Stove_FetchAchievement(p.Get(), &Stove::OnAchievement, r);
			return true;
		});
	}

	static bool requestAllAchievement(tTJSVariant cb) {
		return submit(TJS_W("requestAllAchievement"), cb, [](Request *r) {
			// pageSize を設定しなければ全件
			auto p = StoveMakeParam<IStoveFetchAchievementsParam>();
			if (!p.IsValid()) return false;
			Stove_FetchAchievements(p.Get(), &Stove::OnAllAchievement, r);
			return true;
		});
	}

	static bool requestUser(tTJSVariant cb) {
		return submit(TJS_W("requestUser"), cb, [](Request *r) {
			// 新 API では同期呼び出し。結果は他の要求と同じくコールバックで返す
			StoveGuard<IStoveUser> user;
			StoveResultGuard res(Stove_GetUser(user.Put()));
			if (res && user.IsValid()) {
				ttstr uid(std::to_wstring(user->GetUserId()).c_str());
				DictBuilder d;
				d.setStr(TJS_W("nickname"), user->GetNickName());
				d.setInt(TJS_W("userId"), (tTVInteger)user->GetUserId());
				d.set(TJS_W("gameUserId"), tTJSVariant(uid)); // 64bit 値を文字列でも返す
				finish(r, d.get());
			} else {
				finish(r, errorText(r, res.GetResultCode(), nullptr, 0));
			}
			return true;
		});
	}

	// pageIndex は 1 起点、pageSize は 1～50 (SDK 3.x の仕様)
	static bool requestRank(ttstr leaderboardId, tTVInteger pageIndex, tTVInteger pageSize, bool includeMyRank, tTJSVariant cb) {
		std::wstring id(leaderboardId.c_str());
		return submit(TJS_W("requestRank"), cb, [=](Request *r) {
			auto p = StoveMakeParam<IStoveFetchRankingParam>();
			if (!p.IsValid()) return false;
			p->SetLeaderboardId(id.c_str());
			p->SetPageIndex((uint32_t)pageIndex);
			p->SetPageSize((uint32_t)pageSize);
			p->SetIncludeMyRank(includeMyRank);
			Stove_FetchRanking(p.Get(), &Stove::OnRank, r);
			return true;
		});
	}

	static tjs_error Factory(Stove **, tjs_int, tTJSVariant **, iTJSDispatch2 *) {
		TVPThrowExceptionMessage(TJS_W("Stove: cannot create instance"));
		return TJS_E_FAIL;
	}

	// -------------------- 毎フレーム処理 --------------------

	virtual void TJS_INTF_METHOD OnContinuousCallback(tjs_uint64 /*tick*/) {
		Stove_RunCallback();
		// SDK のコールバック内で TJS を呼ぶと、例外や uninit が SDK の処理を
		// 突き抜けてしまうので、結果を溜めておき SDK から戻った後で配る
		dispatchCompleted();
	}

private:
	typedef std::function<bool(Request*)> Issue;
	struct Waiting   { std::unique_ptr<Request> req; Issue issue; };
	struct Completed { tTJSVariant callback; tTJSVariant result; };

	Stove() : env(L"LIVE"), waitTime(60000), launchLauncher(1), inited(false) {
		appKey = getResourceKey(IDS_STOVE_APPKEY);
		gameId = getResourceKey(IDS_STOVE_GAMEID);
		TVPAddContinuousEventHook(this);
	}

public:
	~Stove() {
		TVPRemoveContinuousEventHook(this);
		// RestartAppIfNecessary だけで終わった場合は呼んではいけない (SDK の指定)
		if (inited) { StoveResultGuard r(Stove_Uninitialize()); }
	}

private:
	bool startInit(tTJSVariant config, tTJSVariant cb) {
		if (config.Type() == tvtObject && config.AsObjectNoAddRef()) {
			getStringValue(config, TJS_W("env"),    env);
			getStringValue(config, TJS_W("appKey"), appKey);
			getStringValue(config, TJS_W("gameId"), gameId);
			getIntValue(config, TJS_W("waitTime"), waitTime);
			getIntValue(config, TJS_W("launchLauncher"), launchLauncher);
		}
		std::unique_ptr<Request> req(newRequest(TJS_W("init"), cb));
		state = INIT_PENDING;
		auto p = StoveMakeParam<IStoveRestartAppIfNecessaryParam>();
		if (!p.IsValid()) {
			Request *r = req.release();
			initFailed(r, errorText(r, k_EStoveCommonResultCode_UnknownError, nullptr, 0));
			return true;
		}
		p->SetEnvironment(env.c_str());
		p->SetGameId(gameId.c_str());
		p->SetAppKey(appKey.c_str());
		p->SetWaitTimeMilliSec((uint32_t)waitTime);
		p->SetLaunchStoveLauncher(launchLauncher != 0);
		Stove_RestartAppIfNecessary(p.Get(), &Stove::OnRestartApp, req.release());
		return true;
	}

	// 要求を発行する。初期化の結果待ちの間に来たものは、初期化が済むまで溜めておく
	static bool submit(const tjs_char *name, const tTJSVariant &cb, const Issue &issue) {
		if (!instance) return false;
		if (state != INIT_COMPLETE && state != INIT_PENDING) return false;
		std::unique_ptr<Request> req(newRequest(name, cb));
		if (state == INIT_PENDING) {
			Waiting w;
			w.req = std::move(req);
			w.issue = issue;
			instance->waiting.push_back(std::move(w));
		} else {
			issueRequest(std::move(req), issue);
		}
		return true;
	}

	static void issueRequest(std::unique_ptr<Request> req, const Issue &issue) {
		Request *r = req.release();
		if (!issue(r)) finish(r, errorText(r, k_EStoveCommonResultCode_InvalidParam, nullptr, 0));
	}

	static Request* newRequest(const tjs_char *name, const tTJSVariant &cb) {
		Request *r = new Request;
		r->callback = cb;
		r->name = name;
		r->generation = generation;
		return r;
	}

	// 結果を配送待ちへ積む (r はここで破棄)
	static void finish(Request *r, const tTJSVariant &result) {
		std::unique_ptr<Request> req(r);
		if (!instance || req->generation != generation) return;
		Completed c;
		c.callback = req->callback;
		c.result = result;
		instance->completed.push_back(c);
	}

	static void dispatchCompleted() {
		if (!instance || instance->completed.empty()) return;
		std::vector<Completed> list;
		list.swap(instance->completed);
		unsigned gen = generation;
		for (auto &c : list) {
			if (c.callback.Type() == tvtObject) {
				tTJSVariantClosure clo = c.callback.AsObjectClosureNoAddRef();
				if (clo.Object) {
					tTJSVariant ret, *args[1] = { &c.result };
					clo.FuncCall(0, NULL, NULL, &ret, 1, args, NULL);
				}
			}
			if (gen != generation) return; // コールバック内で uninit された
		}
	}

	// -------------------- エラー文字列 --------------------

	static tTJSVariant errorText(const Request *r, uint32_t code, const wchar_t *msg, int32_t external) {
		ttstr s = ttstr(r->name) + TJS_W(" failed (code:") + ttstr((tjs_int)code);
		if (external) s += ttstr(TJS_W(", ext:")) + ttstr((tjs_int)external);
		s += TJS_W(")");
		if (msg && *msg) s += ttstr(TJS_W(" ")) + ttstr(msg);
		return tTJSVariant(s);
	}

	// 失敗ならエラー結果を積んで true を返す
	static bool failed(const IStoveCallbackResult *cr, Request *r, bool hasData) {
		const IStoveResult *res = cr->GetResult();
		if (res && res->IsSuccessful() && hasData) return false;
		finish(r, callbackError(cr, r));
		return true;
	}
	static tTJSVariant callbackError(const IStoveCallbackResult *cr, const Request *r) {
		const IStoveResult *res = cr->GetResult();
		uint32_t code = (res && !res->IsSuccessful()) ? res->GetResultCode() : (uint32_t)k_EStoveCommonResultCode_NullEntity;
		return errorText(r, code, cr->GetErrorMessage(), cr->GetExternalError());
	}

	// -------------------- SDK コールバック --------------------

	static void initFailed(Request *r, const tTJSVariant &message) {
		state = INIT_FAIL;
		finish(r, message);
		std::vector<Waiting> list;
		list.swap(instance->waiting);
		for (auto &w : list) finish(w.req.release(), message);
	}

	static void STOVE_API OnRestartApp(const IStoveCallbackResult *cr, const IStoveRestartAppIfNecessaryOutcome *outcome) {
		Request *r = static_cast<Request*>(cr->GetUserData());
		if (!instance || r->generation != generation) { delete r; return; }

		const IStoveResult *res = cr->GetResult();
		if (!res || !res->IsSuccessful() || !outcome) {
			initFailed(r, callbackError(cr, r));
			return;
		}
		if (outcome->IsRestartRequired()) {
			instance->waiting.clear();
			state = INIT_RESTART;
			finish(r, tTJSVariant((tjs_int)INIT_RESTART));
			return;
		}

		// ポップアップ・課金は使わないので initParam は渡さない (Base だけ初期化)
		StoveResultGuard ir(Stove_Initialize(nullptr));
		if (!ir) {
			uint32_t code = ir.GetResultCode();
			// 途中まで初期化されていることがあるので片付けて、再試行できる状態へ戻す
			StoveResultGuard ur(Stove_Uninitialize());
			initFailed(r, errorText(r, code, nullptr, 0));
			return;
		}
		instance->inited = true;
		state = INIT_COMPLETE;
		finish(r, tTJSVariant((tjs_int)INIT_COMPLETE));

		std::vector<Waiting> list;
		list.swap(instance->waiting);
		for (auto &w : list) issueRequest(std::move(w.req), w.issue);
	}

	static void STOVE_API OnOwnership(const IStoveCallbackResult *cr, const IStoveOwnershipList *list) {
		Request *r = static_cast<Request*>(cr->GetUserData());
		if (failed(cr, r, list != nullptr)) return;
		ArrayBuilder arr;
		for (uint32_t i = 0, n = list->GetCount(); i < n; i++) {
			const IStoveOwnership *o = list->GetAt(i);
			if (!o) continue;
			DictBuilder d;
			d.setStr(TJS_W("gameId"),        o->GetGameId());
			d.setInt(TJS_W("gameCode"),      o->GetGameCode());
			d.setInt(TJS_W("ownershipCode"), o->GetOwnershipCode());
			d.setInt(TJS_W("purchaseDate"),  (tTVInteger)o->GetPurchaseDate());
			arr.add(d.get());
		}
		finish(r, arr.get());
	}

	static void STOVE_API OnStat(const IStoveCallbackResult *cr, const IStoveStat *stat) {
		Request *r = static_cast<Request*>(cr->GetUserData());
		if (failed(cr, r, stat != nullptr)) return;
		const IStoveStatFullId *id = stat->GetStatsFullId();
		DictBuilder d;
		d.setStr(TJS_W("gameId"), id ? id->GetGameId()  : nullptr);
		d.setStr(TJS_W("statId"), id ? id->GetStatsId() : nullptr);
		d.setInt(TJS_W("currentValue"), stat->GetCurrentValue());
		d.setInt(TJS_W("updatedAt"), (tTVInteger)stat->GetUpdatedAt());
		finish(r, d.get());
	}

	static void STOVE_API OnSetStat(const IStoveCallbackResult *cr, const IStoveSetStatOutcome *o) {
		Request *r = static_cast<Request*>(cr->GetUserData());
		if (failed(cr, r, o != nullptr)) return;
		DictBuilder d;
		d.setInt(TJS_W("currentValue"), o->GetCurrentValue());
		d.setInt(TJS_W("updated"), o->IsUpdated() ? 1 : 0);
		d.setStr(TJS_W("errorMessage"), o->GetErrorMessage());
		finish(r, d.get());
	}

	static tTJSVariant achievementToDict(const IStoveAchievement *a) {
		const IStoveAchievementCondition *c = a->GetCondition();
		DictBuilder d;
		d.setStr(TJS_W("achievementId"),  a->GetAchievementId());
		d.setStr(TJS_W("name"),           a->GetName());
		d.setStr(TJS_W("description"),    a->GetDescription());
		d.setStr(TJS_W("defaultImage"),   a->GetDefaultImage());
		d.setStr(TJS_W("achievedImage"),  a->GetAchievedImage());
		d.setInt(TJS_W("goalValue"),      c ? c->GetGoalValue() : 0);
		d.setStr(TJS_W("valueOperation"), c ? c->GetValueOperation() : nullptr);
		d.setStr(TJS_W("type"),           c ? c->GetType() : nullptr);
		d.setInt(TJS_W("value"),          a->GetValue());
		d.setStr(TJS_W("status"),         a->GetStatus());
		return d.get();
	}

	static void STOVE_API OnAchievement(const IStoveCallbackResult *cr, const IStoveAchievement *a) {
		Request *r = static_cast<Request*>(cr->GetUserData());
		if (failed(cr, r, a != nullptr)) return;
		finish(r, achievementToDict(a));
	}

	static void STOVE_API OnAllAchievement(const IStoveCallbackResult *cr, const IStoveAchievementList *list) {
		Request *r = static_cast<Request*>(cr->GetUserData());
		if (failed(cr, r, list != nullptr)) return;
		ArrayBuilder arr;
		for (uint32_t i = 0, n = list->GetCount(); i < n; i++) {
			if (const IStoveAchievement *a = list->GetAt(i)) arr.add(achievementToDict(a));
		}
		finish(r, arr.get());
	}

	static void STOVE_API OnRank(const IStoveCallbackResult *cr, const IStoveRanking *list) {
		Request *r = static_cast<Request*>(cr->GetUserData());
		if (failed(cr, r, list != nullptr)) return;
		ArrayBuilder arr;
		for (uint32_t i = 0, n = list->GetCount(); i < n; i++) {
			const IStoveRank *k = list->GetAt(i);
			if (!k) continue;
			DictBuilder d;
			d.setInt(TJS_W("score"),        k->GetScore());
			d.setInt(TJS_W("rank"),         k->GetRank());
			d.setStr(TJS_W("nickname"),     k->GetNickname());
			d.setStr(TJS_W("profileImage"), k->GetProfileImage());
			arr.add(d.get());
		}
		DictBuilder root;
		root.setInt(TJS_W("totalCount"), list->GetTotalCount());
		root.set(TJS_W("items"), arr.get());
		finish(r, root.get());
	}

	std::wstring env, appKey, gameId;
	int waitTime;
	int launchLauncher;
	bool inited;
	std::vector<Waiting>   waiting;   //< 初期化待ちの要求
	std::vector<Completed> completed; //< TJS へ配る結果

	static Stove *instance;
	static int state;
	static unsigned generation;
};

Stove *Stove::instance = nullptr;
int Stove::state = Stove::INIT_NONE;
unsigned Stove::generation = 0;

NCB_REGISTER_CLASS(Stove) {
	Factory(&Class::Factory);

	NCB_METHOD(init);
	NCB_METHOD(uninit);

	NCB_PROPERTY_RO(initState, getInitState);
	Variant("STOVE_PC_INIT_NONE",     (int)Class::INIT_NONE);
	Variant("STOVE_PC_INIT_PENDING",  (int)Class::INIT_PENDING);
	Variant("STOVE_PC_INIT_FAIL",     (int)Class::INIT_FAIL);
	Variant("STOVE_PC_INIT_COMPLETE", (int)Class::INIT_COMPLETE);
	Variant("STOVE_PC_INIT_RESTART",  (int)Class::INIT_RESTART);

	Variant("OWNERSHIP_ACQUIRE", (int)k_EStoveOwnershipCode_Acquire);
	Variant("OWNERSHIP_LOSE",    (int)k_EStoveOwnershipCode_Lose);
	Variant("GAMECODE_BASIC",    (int)k_EStoveOwnershipGameCode_Basic);
	Variant("GAMECODE_DEMO",     (int)k_EStoveOwnershipGameCode_Demo);
	Variant("GAMECODE_DLC",      (int)k_EStoveOwnershipGameCode_Dlc);

	NCB_PROPERTY_RO(gameId, getGameId);
	NCB_PROPERTY_RO(sdkVersion, getSdkVersion);

	NCB_METHOD(requestOwnership);
	NCB_METHOD(requestStat);
	NCB_METHOD(setStat);
	NCB_METHOD(requestAchievement);
	NCB_METHOD(requestAllAchievement);
	NCB_METHOD(requestUser);
	NCB_METHOD(requestRank);
}

NCB_REGISTER_CALLBACK(PostRegist, 0, Stove::uninit, 0_unregisterStove);
