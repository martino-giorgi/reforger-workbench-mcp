/**
 * EMCP_WB_Util.c - Shared helpers for the EnfusionMCP handlers.
 *
 * Not a NET API handler: only static functions used by the EMCP_WB_* classes.
 */

class EMCP_WB_Util
{
	//------------------------------------------------------------------------------------------------
	static string V(vector v)
	{
		return v[0].ToString() + " " + v[1].ToString() + " " + v[2].ToString();
	}

	//------------------------------------------------------------------------------------------------
	//! "x y z" (spaces or commas) -> vector. Missing parts stay 0.
	static vector ParseVec(string str)
	{
		vector result = "0 0 0";
		if (str.IsEmpty())
			return result;

		str.Replace(",", " ");
		array<string> parts = {};
		str.Split(" ", parts, true);
		for (int i = 0; i < parts.Count() && i < 3; i++)
		{
			result[i] = parts[i].ToFloat();
		}

		return result;
	}

	//------------------------------------------------------------------------------------------------
	//! True while the World Editor is running the game (Play). Works in both modes.
	//! \param[out] detail raw probe values, to diagnose a wrong answer
	static string DetectMode(out string detail)
	{
		WorldEditor worldEditor = Workbench.GetModule(WorldEditor);
		if (!worldEditor)
		{
			detail = "WorldEditor module not open";
			return "no_world_editor";
		}

		bool inPlay;
		bool hasController;
		ArmaReforgerScripted game = GetGame();
		if (game)
		{
			inPlay = game.InPlayMode();
			hasController = game.GetPlayerController() != null;
		}

		WorldEditorAPI api = worldEditor.GetApi();
		if (!api)
		{
			// No API: either the game is running, or the World Editor has no world loaded at all
			detail = "api=null inPlay=" + inPlay.ToString() + " controller=" + hasController.ToString();
			if (inPlay || hasController)
				return "play";

			return "no_world";
		}

		bool apiGame = api.IsGameMode();
		bool apiEdit = api.IsEditMode();
		detail = "apiGame=" + apiGame.ToString() + " apiEdit=" + apiEdit.ToString();
		detail += " inPlay=" + inPlay.ToString() + " controller=" + hasController.ToString();

		if (apiGame)
			return "play";

		if (hasController && !apiEdit)
			return "play";

		return "edit";
	}

	//------------------------------------------------------------------------------------------------
	//! Terrain height that also works in a sub-scene world (GetTerrainSurfaceY alone returns 0 there).
	static float SurfaceY(WorldEditorAPI api, float x, float z)
	{
		// While the game runs the editor terrain queries answer garbage (-256): ask the game world
		if (api.IsGameMode() && GetGame() && GetGame().GetWorld())
			return GetGame().GetWorld().GetSurfaceY(x, z);

		float y;
		if (api.TryGetTerrainSurfaceY(x, z, y))
			return y;

		BaseWorld world = api.GetWorld();
		if (world)
			return world.GetSurfaceY(x, z);

		return 0;
	}

	//------------------------------------------------------------------------------------------------
	//! Layer id from a layer name/path or a numeric id, in the current sub-scene.
	//! Empty = active layer. Returns -1 when it does not exist (and create is false).
	static int ResolveLayer(WorldEditorAPI api, string layer, bool create, out string info)
	{
		int subScene = api.GetCurrentSubScene();
		if (layer.IsEmpty())
		{
			int active = api.GetCurrentEntityLayerId();
			info = "active layer '" + api.GetSubsceneLayerPath(subScene, active) + "' id " + active;
			return active;
		}

		if (layer.ToInt().ToString() == layer)
		{
			int numeric = layer.ToInt();
			info = "layer id " + numeric + " '" + api.GetSubsceneLayerPath(subScene, numeric) + "'";
			return numeric;
		}

		// GetSubsceneLayerId answers 0 for a layer that does not exist: the path has to be checked too
		int id = api.GetSubsceneLayerId(subScene, layer);
		string found = api.GetSubsceneLayerPath(subScene, id);
		if (id >= 0 && !found.IsEmpty() && found.EndsWith(layer))
		{
			info = "layer '" + found + "' id " + id;
			return id;
		}

		if (!create)
		{
			info = "layer '" + layer + "' not found in sub-scene " + subScene;
			return -1;
		}

		string path = api.CreateSubsceneLayer(subScene, layer);
		id = api.GetSubsceneLayerId(subScene, path);
		found = api.GetSubsceneLayerPath(subScene, id);
		if (found.IsEmpty() || !found.EndsWith(layer))
		{
			info = "layer '" + layer + "' could not be created (path '" + path + "', found '" + found + "')";
			return -1;
		}

		info = "created layer '" + path + "' id " + id;
		return id;
	}

	//------------------------------------------------------------------------------------------------
	//! Entity by name; "@text" = first unnamed/any entity of the current sub-scene whose prefab path contains text.
	static IEntitySource FindByName(WorldEditorAPI api, string name)
	{
		if (name.IsEmpty())
			return null;

		int count = api.GetEditorEntityCount();
		if (!name.StartsWith("@"))
		{
			IEntitySource direct = api.FindEntityByName(name);
			if (direct)
				return direct;

			for (int i = count - 1; i >= 0; i--)
			{
				IEntitySource src = api.GetEditorEntity(i);
				if (src && src.GetName() == name)
					return src;
			}

			return null;
		}

		string wanted = name.Substring(1, name.Length() - 1);
		int subScene = api.GetCurrentSubScene();
		for (int k = count - 1; k >= 0; k--)
		{
			IEntitySource candidate = api.GetEditorEntity(k);
			if (!candidate || candidate.GetSubScene() != subScene)
				continue;

			BaseContainer ancestor = candidate.GetAncestor();
			if (ancestor && ancestor.GetResourceName().Contains(wanted))
				return candidate;
		}

		return null;
	}

	//------------------------------------------------------------------------------------------------
	//! Some prefabs (walls, buildings) store their height relative to the terrain: created with
	//! absolute coordinates they end up at twice the height. If so, make the height relative.
	static void FixHeight(WorldEditorAPI api, IEntitySource src, vector wanted, float dy)
	{
		IEntity entity = api.SourceToEntity(src);
		if (!entity)
			return;

		if (Math.AbsFloat(entity.GetOrigin()[1] - wanted[1]) < 0.5)
			return;

		vector relative = Vector(wanted[0], dy, wanted[2]);
		api.SetVariableValue(src, null, "coords", V(relative));
	}

	//------------------------------------------------------------------------------------------------
	//! File name of a prefab path, without folders and GUID.
	static string ShortPrefab(string prefab)
	{
		int slash = prefab.LastIndexOf("/");
		if (slash >= 0)
			return prefab.Substring(slash + 1, prefab.Length() - slash - 1);

		return prefab;
	}
}
