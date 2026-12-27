/**
 * EMCP_WB_Reload.c - Script reload handler
 *
 * Recompiles and reloads the scripts (game and Workbench ones) through the menu action
 * "Plugins > Settings > Reload WB Scripts" of the World Editor, the only path that is known
 * to work from script. The reload tears down the script VM this handler runs in, so the
 * caller usually gets a timeout instead of an answer: it must poll EMCP_WB_Ping afterwards.
 *
 * If the world has unsaved changes Workbench opens a modal "save changes" dialog that blocks
 * the reload until someone clicks: pass save = 1 to save the world first.
 *
 * Called via NET API TCP protocol: APIFunc = "EMCP_WB_Reload"
 */

class EMCP_WB_ReloadRequest : JsonApiStruct
{
	string target;
	int save;

	void EMCP_WB_ReloadRequest()
	{
		RegV("target");
		RegV("save");
	}
}

class EMCP_WB_ReloadResponse : JsonApiStruct
{
	string status;
	string message;

	void EMCP_WB_ReloadResponse()
	{
		RegV("status");
		RegV("message");
	}
}

class EMCP_WB_Reload : NetApiHandler
{
	override JsonApiStruct GetRequest()
	{
		return new EMCP_WB_ReloadRequest();
	}

	override JsonApiStruct GetResponse(JsonApiStruct request)
	{
		EMCP_WB_ReloadRequest req = EMCP_WB_ReloadRequest.Cast(request);
		EMCP_WB_ReloadResponse resp = new EMCP_WB_ReloadResponse();
		resp.status = "error";

		string detail;
		string mode = EMCP_WB_Util.DetectMode(detail);
		if (mode == "play")
		{
			resp.message = "Cannot reload scripts in play mode: stop the game first";
			return resp;
		}

		// The reload action lives in the World Editor menus
		Workbench.OpenModule(WorldEditor);
		WorldEditor worldEditor = Workbench.GetModule(WorldEditor);
		if (!worldEditor)
		{
			resp.message = "WorldEditor module not available (open the World Editor)";
			return resp;
		}

		string saved;
		if (req.save == 1)
		{
			WorldEditorAPI api = worldEditor.GetApi();
			string worldPath;
			if (api)
				api.GetWorldPath(worldPath);

			if (!worldPath.IsEmpty())
			{
				if (worldEditor.Save())
					saved = "world saved, ";
				else
					saved = "world save returned false, ";
			}
		}

		array<string> menuPath = {"Plugins", "Settings", "Reload WB Scripts"};
		bool executed = worldEditor.ExecuteAction(menuPath);
		if (!executed)
		{
			resp.message = saved + "menu action 'Plugins > Settings > Reload WB Scripts' was not found";
			return resp;
		}

		resp.status = "ok";
		resp.message = saved + "script reload triggered";
		return resp;
	}
}
