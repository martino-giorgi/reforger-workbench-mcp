/**
 * EMCP_WB_Exec.c - Run Enforce Script text at runtime, without reloading anything.
 *
 * The text is compiled into a throw-away child module of the WorkbenchGame module, so it sees
 * every game and Workbench class, in edit mode and in play mode alike. A compile error comes
 * back as text with a line number and leaves everything that is loaded untouched.
 *
 * The code must define:   void EMCP_Run(EMCP_WB_ExecContext ctx)
 * and reports through ctx.Out("text"). ctx.arg carries the caller's argument string.
 *
 * keep = 1 keeps the compiled module alive after the call: required whenever the code hands
 * out callbacks (CallLater, invokers), which would otherwise point into freed code. Kept
 * modules are released with action "release", which first calls their optional
 * void EMCP_Stop().
 *
 * Called via NET API TCP protocol: APIFunc = "EMCP_WB_Exec"
 */

class EMCP_WB_ExecContext
{
	protected static const int MAX_LINES = 500;

	string arg;
	protected ref array<string> m_aLines = {};
	protected int m_iDropped;

	//------------------------------------------------------------------------------------------------
	void Out(string text)
	{
		if (m_aLines.Count() >= MAX_LINES)
		{
			m_iDropped++;
			return;
		}

		m_aLines.Insert(text);
	}

	//------------------------------------------------------------------------------------------------
	string Text()
	{
		string result;
		foreach (string line : m_aLines)
		{
			result += line + "\n";
		}

		if (m_iDropped > 0)
			result += "... " + m_iDropped + " more line(s) dropped\n";

		return result;
	}
}

class EMCP_WB_ExecRequest : JsonApiStruct
{
	string action;
	string code;
	string arg;
	int keep;

	void EMCP_WB_ExecRequest()
	{
		RegV("action");
		RegV("code");
		RegV("arg");
		RegV("keep");
	}
}

class EMCP_WB_ExecResponse : JsonApiStruct
{
	string status;
	string message;
	string output;
	string error;
	int errorLine;
	int kept;
	string mode;

	void EMCP_WB_ExecResponse()
	{
		RegV("status");
		RegV("message");
		RegV("output");
		RegV("error");
		RegV("errorLine");
		RegV("kept");
		RegV("mode");
	}
}

class EMCP_WB_Exec : NetApiHandler
{
	protected static ref array<ref ScriptModule> s_aKept = {};

	//------------------------------------------------------------------------------------------------
	override JsonApiStruct GetRequest()
	{
		return new EMCP_WB_ExecRequest();
	}

	//------------------------------------------------------------------------------------------------
	override JsonApiStruct GetResponse(JsonApiStruct request)
	{
		EMCP_WB_ExecRequest req = EMCP_WB_ExecRequest.Cast(request);
		EMCP_WB_ExecResponse resp = new EMCP_WB_ExecResponse();
		resp.status = "error";

		string detail;
		resp.mode = EMCP_WB_Util.DetectMode(detail);

		if (req.action == "release")
		{
			int released = s_aKept.Count();
			foreach (ScriptModule keptModule : s_aKept)
			{
				if (!keptModule)
					continue;

				int ignored;
				keptModule.Call(null, "EMCP_Stop", false, ignored);
			}

			s_aKept.Clear();
			resp.status = "ok";
			resp.message = "Released " + released + " kept module(s)";
			return resp;
		}

		if (req.code.IsEmpty())
		{
			resp.message = "code parameter required";
			resp.kept = s_aKept.Count();
			return resp;
		}

		ScriptModule parent = Workbench.GetWBGameScriptModule();
		if (!parent)
		{
			resp.message = "The WorkbenchGame script module is not available";
			return resp;
		}

		string compileError;
		int compileLine;
		ScriptModule compiled = ScriptModule.CompileScript(parent, req.code, compileError, compileLine);
		if (!compiled)
		{
			resp.status = "compileError";
			resp.error = compileError;
			resp.errorLine = compileLine;
			resp.message = "Compile error at line " + compileLine + ": " + compileError;
			return resp;
		}

		EMCP_WB_ExecContext ctx = new EMCP_WB_ExecContext();
		ctx.arg = req.arg;

		int returned;
		bool called = compiled.Call(null, "EMCP_Run", false, returned, ctx);
		resp.output = ctx.Text();
		if (!called)
		{
			resp.message = "Compiled, but the entry point 'void EMCP_Run(EMCP_WB_ExecContext ctx)' could not be called";
			return resp;
		}

		if (req.keep == 1)
			s_aKept.Insert(compiled);

		resp.kept = s_aKept.Count();
		resp.status = "ok";
		resp.message = "Executed";
		return resp;
	}
}
