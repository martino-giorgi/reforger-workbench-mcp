/**
 * EMCP_WB_Input.c - Simulated player input for play mode.
 *
 * Input actions are fed to the engine's InputManager every frame, exactly where the game
 * reads them: the character walks, aims, fires and drives as if the keys were held. No window
 * focus is needed and no real key is ever pressed.
 *
 * Nothing can stay stuck: every hold has a duration, every press a frame count, and
 * "release" clears everything.
 *
 * Actions (all the input goes in "data"):
 *   hold     "Action value seconds;Action value seconds;..."   e.g. "CharacterForward 1 2"
 *   press    "Action [frames]"            one-frame press by default: what toggles need
 *   release  ""                           stop every simulated input
 *   status   ""                           what is being held right now
 *   list     "[filter]"                   input action names known to the engine
 *   context  "ContextName"                activate an input context every frame (e.g. CarContext)
 *
 * Called via NET API TCP protocol: APIFunc = "EMCP_WB_Input"
 */

class EMCP_WB_InputDriver
{
	//! Longest hold accepted, seconds
	static const float MAX_HOLD = 30;

	protected static ref map<string, float> s_mValue = new map<string, float>();
	protected static ref map<string, int> s_mUntil = new map<string, int>();
	protected static ref map<string, int> s_mFrames = new map<string, int>();
	protected static string s_sContext;
	protected static int s_iContextUntil;
	protected static bool s_bTicking;
	protected static int s_iTicks;

	//------------------------------------------------------------------------------------------------
	static void Hold(string action, float value, float seconds)
	{
		if (seconds > MAX_HOLD)
			seconds = MAX_HOLD;

		s_mValue.Set(action, value);
		int holdMs = seconds * 1000;
		s_mUntil.Set(action, System.GetTickCount() + holdMs);
		Start();
	}

	//------------------------------------------------------------------------------------------------
	static void Press(string action, int frames)
	{
		if (frames < 1)
			frames = 1;

		s_mFrames.Set(action, frames);
		Start();
	}

	//------------------------------------------------------------------------------------------------
	static void Context(string name, float seconds)
	{
		s_sContext = name;
		int contextMs = seconds * 1000;
		s_iContextUntil = System.GetTickCount() + contextMs;
		Start();
	}

	//------------------------------------------------------------------------------------------------
	static void ReleaseAll()
	{
		ArmaReforgerScripted game = GetGame();
		InputManager input;
		if (game)
			input = game.GetInputManager();

		if (input)
		{
			foreach (string action, float value : s_mValue)
			{
				input.SetActionValue(action, 0);
			}

			foreach (string pressed, int frames : s_mFrames)
			{
				input.SetActionValue(pressed, 0);
			}
		}

		s_mValue.Clear();
		s_mUntil.Clear();
		s_mFrames.Clear();
		s_sContext = "";
		Stop();
	}

	//------------------------------------------------------------------------------------------------
	static string Describe()
	{
		string result = "ticking=" + s_bTicking.ToString() + " ticks=" + s_iTicks;
		int now = System.GetTickCount();
		foreach (string action, float value : s_mValue)
		{
			float left = (s_mUntil.Get(action) - now) / 1000;
			result += "\nhold " + action + " = " + value.ToString() + " for " + left.ToString() + " s more";
		}

		foreach (string pressed, int frames : s_mFrames)
		{
			result += "\npress " + pressed + " (" + frames + " frame(s) left)";
		}

		if (!s_sContext.IsEmpty())
			result += "\ncontext " + s_sContext;

		return result;
	}

	//------------------------------------------------------------------------------------------------
	protected static void Start()
	{
		if (s_bTicking)
			return;

		ArmaReforgerScripted game = GetGame();
		if (!game || !game.GetCallqueue())
			return;

		s_bTicking = true;
		game.GetCallqueue().CallLater(Tick, 0, true);
	}

	//------------------------------------------------------------------------------------------------
	protected static void Stop()
	{
		if (!s_bTicking)
			return;

		s_bTicking = false;
		ArmaReforgerScripted game = GetGame();
		if (game && game.GetCallqueue())
			game.GetCallqueue().Remove(Tick);
	}

	//------------------------------------------------------------------------------------------------
	//! Runs every frame while anything is held
	static void Tick()
	{
		s_iTicks++;
		ArmaReforgerScripted game = GetGame();
		InputManager input;
		if (game)
			input = game.GetInputManager();

		// The game ended under us: drop everything
		if (!input || !game.GetPlayerController())
		{
			s_mValue.Clear();
			s_mUntil.Clear();
			s_mFrames.Clear();
			s_sContext = "";
			Stop();
			return;
		}

		int now = System.GetTickCount();
		if (!s_sContext.IsEmpty())
		{
			if (now >= s_iContextUntil)
				s_sContext = "";
			else
				input.ActivateContext(s_sContext);
		}

		array<string> expired = {};
		foreach (string action, float value : s_mValue)
		{
			if (now >= s_mUntil.Get(action))
			{
				input.SetActionValue(action, 0);
				expired.Insert(action);
			}
			else
			{
				input.SetActionValue(action, value);
			}
		}

		foreach (string gone : expired)
		{
			s_mValue.Remove(gone);
			s_mUntil.Remove(gone);
		}

		array<string> done = {};
		foreach (string pressed, int frames : s_mFrames)
		{
			if (frames <= 0)
			{
				input.SetActionValue(pressed, 0);
				done.Insert(pressed);
			}
			else
			{
				input.SetActionValue(pressed, 1);
				s_mFrames.Set(pressed, frames - 1);
			}
		}

		foreach (string finished : done)
		{
			s_mFrames.Remove(finished);
		}

		if (s_mValue.Count() == 0 && s_mFrames.Count() == 0 && s_sContext.IsEmpty())
			Stop();
	}
}

class EMCP_WB_InputRequest : JsonApiStruct
{
	string action;
	string data;

	void EMCP_WB_InputRequest()
	{
		RegV("action");
		RegV("data");
	}
}

class EMCP_WB_InputResponse : JsonApiStruct
{
	string status;
	string message;
	string data;
	string mode;
	int count;

	void EMCP_WB_InputResponse()
	{
		RegV("status");
		RegV("message");
		RegV("data");
		RegV("mode");
		RegV("count");
	}
}

class EMCP_WB_Input : NetApiHandler
{
	//------------------------------------------------------------------------------------------------
	override JsonApiStruct GetRequest()
	{
		return new EMCP_WB_InputRequest();
	}

	//------------------------------------------------------------------------------------------------
	override JsonApiStruct GetResponse(JsonApiStruct request)
	{
		EMCP_WB_InputRequest req = EMCP_WB_InputRequest.Cast(request);
		EMCP_WB_InputResponse resp = new EMCP_WB_InputResponse();
		resp.status = "error";

		string detail;
		resp.mode = EMCP_WB_Util.DetectMode(detail);

		if (req.action == "release")
		{
			EMCP_WB_InputDriver.ReleaseAll();
			resp.status = "ok";
			resp.message = "All simulated input released";
			return resp;
		}

		if (req.action == "status")
		{
			resp.data = EMCP_WB_InputDriver.Describe();
			resp.status = "ok";
			return resp;
		}

		ArmaReforgerScripted game = GetGame();
		if (!game || !game.GetInputManager() || !game.GetPlayerController())
		{
			resp.message = "The game is not running (" + detail + "): start play mode first";
			return resp;
		}

		InputManager input = game.GetInputManager();
		array<string> p = {};

		if (req.action == "list")
		{
			string filter = req.data;
			filter.ToLower();
			int total = input.GetActionCount();
			int listed;
			for (int i = 0; i < total; i++)
			{
				string name = input.GetActionName(i);
				if (!filter.IsEmpty())
				{
					string lower = name;
					lower.ToLower();
					if (!lower.Contains(filter))
						continue;
				}

				resp.data += name + "\n";
				listed++;
			}

			resp.count = listed;
			resp.message = listed.ToString() + " of " + total.ToString() + " input actions";
			resp.status = "ok";
			return resp;
		}

		if (req.action == "context")
		{
			req.data.Split(" ", p, true);
			if (p.Count() == 0)
			{
				resp.message = "context needs 'ContextName [seconds]'";
				return resp;
			}

			float contextSeconds = 10;
			if (p.Count() > 1)
				contextSeconds = p[1].ToFloat();

			EMCP_WB_InputDriver.Context(p[0], contextSeconds);
			resp.status = "ok";
			resp.message = "Context " + p[0] + " active for " + contextSeconds.ToString() + " s";
			return resp;
		}

		if (req.action == "hold")
		{
			array<string> items = {};
			req.data.Split(";", items, true);
			int held;
			foreach (string item : items)
			{
				p.Clear();
				item.Split(" ", p, true);
				if (p.Count() < 3)
				{
					resp.message = "hold needs 'Action value seconds' (got '" + item + "')";
					return resp;
				}

				EMCP_WB_InputDriver.Hold(p[0], p[1].ToFloat(), p[2].ToFloat());
				held++;
			}

			resp.count = held;
			resp.status = "ok";
			resp.message = "Holding " + held + " action(s)";
			return resp;
		}

		if (req.action == "press")
		{
			req.data.Split(" ", p, true);
			if (p.Count() == 0)
			{
				resp.message = "press needs 'Action [frames]'";
				return resp;
			}

			int pressFrames = 1;
			if (p.Count() > 1)
				pressFrames = p[1].ToInt();

			EMCP_WB_InputDriver.Press(p[0], pressFrames);
			resp.status = "ok";
			resp.message = "Pressed " + p[0] + " for " + pressFrames + " frame(s)";
			return resp;
		}

		resp.message = "Unknown action: " + req.action + ". Valid: hold, press, release, status, list, context";
		return resp;
	}
}
