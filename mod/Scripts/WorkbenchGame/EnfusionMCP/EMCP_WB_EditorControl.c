/**
 * EMCP_WB_EditorControl.c - Editor mode control handler
 *
 * Supports actions: play, stop, save, undo, redo, openResource
 * Called via NET API TCP protocol: APIFunc = "EMCP_WB_EditorControl"
 */

class EMCP_WB_EditorControlRequest : JsonApiStruct
{
	string action;
	bool debugMode;
	bool fullScreen;
	string path;

	void EMCP_WB_EditorControlRequest()
	{
		RegV("action");
		RegV("debugMode");
		RegV("fullScreen");
		RegV("path");
	}
}

class EMCP_WB_EditorControlResponse : JsonApiStruct
{
	string status;
	string action;
	string message;
	string mode;

	void EMCP_WB_EditorControlResponse()
	{
		RegV("status");
		RegV("action");
		RegV("message");
		RegV("mode");
	}
}

class EMCP_WB_EditorControl : NetApiHandler
{
	override JsonApiStruct GetRequest()
	{
		return new EMCP_WB_EditorControlRequest();
	}

	override JsonApiStruct GetResponse(JsonApiStruct request)
	{
		EMCP_WB_EditorControlRequest req = EMCP_WB_EditorControlRequest.Cast(request);
		EMCP_WB_EditorControlResponse resp = new EMCP_WB_EditorControlResponse();
		resp.action = req.action;
		resp.status = "error";

		string detail;
		string mode = EMCP_WB_Util.DetectMode(detail);

		if (req.action == "openResource")
		{
			if (req.path == "")
			{
				resp.message = "path parameter required for openResource action";
				return resp;
			}

			string lowerPath = req.path;
			lowerPath.ToLower();
			bool opened;
			if (lowerPath.EndsWith(".ent"))
			{
				// A world: the World Editor has to be open before it can load anything
				if (mode == "play")
				{
					resp.message = "Cannot open a world while the game is running: stop play mode first";
					return resp;
				}

				Workbench.OpenModule(WorldEditor);
				WorldEditor worldModule = Workbench.GetModule(WorldEditor);
				if (!worldModule)
				{
					resp.message = "The World Editor module could not be opened";
					return resp;
				}

				opened = worldModule.SetOpenedResource(req.path);
			}
			else
			{
				opened = Workbench.OpenResource(req.path);
			}

			if (!opened)
			{
				resp.message = "The resource could not be opened: " + req.path;
				return resp;
			}

			resp.status = "ok";
			resp.message = "Opened resource: " + req.path;
			resp.mode = EMCP_WB_Util.DetectMode(detail);
			return resp;
		}

		WorldEditor worldEditor = Workbench.GetModule(WorldEditor);
		if (!worldEditor || mode == "no_world")
		{
			resp.mode = mode;
			resp.message = "No world is loaded in the World Editor (" + detail + "): open a world (.ent) first";
			return resp;
		}

		if (req.action == "play")
		{
			if (mode == "play")
			{
				resp.message = "Already in play mode";
			}
			else
			{
				worldEditor.SwitchToGameMode(req.debugMode, req.fullScreen);
				resp.message = "Switching to play mode";
			}

			resp.status = "ok";
		}
		else if (req.action == "stop")
		{
			if (mode == "edit")
			{
				resp.message = "Already in edit mode";
			}
			else
			{
				worldEditor.SwitchToEditMode();
				resp.message = "Switching to edit mode";
			}

			resp.status = "ok";
		}
		else if (req.action == "save" || req.action == "saveAs")
		{
			if (mode == "play")
			{
				resp.message = "Cannot save while the game is running: stop play mode first";
				return resp;
			}

			if (worldEditor.Save())
				resp.message = "World saved";
			else
				resp.message = "Save returned false (may already be up to date)";

			if (req.action == "saveAs")
				resp.message += " (Save As is not exposed to scripts: saved in place)";

			resp.status = "ok";
		}
		else if (req.action == "undo" || req.action == "redo")
		{
			array<string> menuPath = {"Edit", "Undo"};
			if (req.action == "redo")
				menuPath[1] = "Redo";

			if (!worldEditor.ExecuteAction(menuPath))
			{
				resp.message = "Menu action Edit > " + menuPath[1] + " is not available";
				return resp;
			}

			resp.status = "ok";
			resp.message = menuPath[1] + " executed";
		}
		else
		{
			resp.message = "Unknown action: " + req.action + ". Valid: play, stop, save, saveAs, undo, redo, openResource";
		}

		resp.mode = EMCP_WB_Util.DetectMode(detail);
		return resp;
	}
}
