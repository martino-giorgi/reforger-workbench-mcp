/**
 * EMCP_WB_Game.c - Test bench for play mode (the game running inside the World Editor).
 *
 * The Workbench hosts the game, so this runs with server authority: it can move the player,
 * hand out items, spawn prefabs, change the time, run user actions and read the UI.
 * All the input goes in the "data" string.
 *
 * Actions:
 *   status                                   player position/health, time of day, open menu
 *   teleport   "x z" | "x y z" [|yaw]        move the player (y omitted = on the terrain)
 *   give       "prefab [count]"              put items in the player's inventory
 *   spawn      "prefab[|x|z|yaw|dy]"         spawn a prefab (no position = 3 m in front of the player)
 *   cleanup                                  delete everything spawned with "spawn"
 *   time       "hours" (e.g. 21.5)           set the time of day
 *   weather    "stateName"                   force a weather state
 *   health     "0..1"                        set the player's health (1 = full heal, 0 = dead)
 *   vehicle    "enter [filter] [driver|passenger|gunner]" | "exit"   seat the player in a nearby vehicle
 *   nearby     "radius [filter]"             entities around the player
 *   actions    "radius [filter]"             user actions available on nearby entities
 *   act        "entityFilter|actionFilter"   perform a user action on the nearest matching entity
 *   menu       "open PresetName" | "close" | "top"
 *   ui         "dump [all] [widgetName]"     widget tree of the top menu (or of the named widget)
 *   click      "widgetName"                  send a click to a widget's handlers
 *   screenshot "path"                        save the viewport to a file (works in edit mode too)
 *
 * Called via NET API TCP protocol: APIFunc = "EMCP_WB_Game"
 */

class EMCP_WB_GameRequest : JsonApiStruct
{
	string action;
	string data;

	void EMCP_WB_GameRequest()
	{
		RegV("action");
		RegV("data");
	}
}

class EMCP_WB_GameResponse : JsonApiStruct
{
	string status;
	string message;
	string data;
	string mode;
	int count;

	void EMCP_WB_GameResponse()
	{
		RegV("status");
		RegV("message");
		RegV("data");
		RegV("mode");
		RegV("count");
	}
}

class EMCP_WB_Game : NetApiHandler
{
	protected static const int MAX_ROWS = 300;
	protected static const int MAX_UI_LINES = 600;

	protected static ref array<EntityID> s_aSpawned = {};

	protected ref array<IEntity> m_aFound = {};
	protected string m_sDump;
	protected int m_iDumpLines;

	//------------------------------------------------------------------------------------------------
	override JsonApiStruct GetRequest()
	{
		return new EMCP_WB_GameRequest();
	}

	//------------------------------------------------------------------------------------------------
	protected bool AddFound(IEntity entity)
	{
		m_aFound.Insert(entity);
		return true;
	}

	//------------------------------------------------------------------------------------------------
	protected static float Round1(float value)
	{
		return Math.Round(value * 10) / 10;
	}

	//------------------------------------------------------------------------------------------------
	protected static string PrefabOf(IEntity entity)
	{
		string prefab;
		EntityPrefabData prefabData = entity.GetPrefabData();
		if (prefabData)
			prefab = prefabData.GetPrefabName();

		if (prefab.IsEmpty())
			return entity.ClassName();

		return EMCP_WB_Util.ShortPrefab(prefab);
	}

	//------------------------------------------------------------------------------------------------
	//! Entities around a point, nearest first, optionally filtered by prefab/entity name
	protected void Collect(vector center, float radius, string filter, bool topLevelOnly)
	{
		filter.ToLower();
		m_aFound.Clear();
		GetGame().GetWorld().QueryEntitiesBySphere(center, radius, AddFound, null, EQueryEntitiesFlags.ALL);

		array<IEntity> kept = {};
		array<float> dist = {};
		foreach (IEntity entity : m_aFound)
		{
			if (!entity)
				continue;

			if (topLevelOnly && entity.GetParent())
				continue;

			if (!filter.IsEmpty())
			{
				string label = PrefabOf(entity) + " " + entity.GetName();
				label.ToLower();
				if (!label.Contains(filter))
					continue;
			}

			float d = vector.Distance(center, entity.GetOrigin());
			int at = 0;
			while (at < dist.Count() && dist[at] <= d)
			{
				at++;
			}

			kept.InsertAt(entity, at);
			dist.InsertAt(d, at);
		}

		m_aFound.Clear();
		foreach (IEntity keptEntity : kept)
		{
			m_aFound.Insert(keptEntity);
		}
	}

	//------------------------------------------------------------------------------------------------
	protected void DumpLine(Widget w, int depth, bool all)
	{
		string line;
		for (int i = 0; i < depth; i++)
		{
			line += "  ";
		}

		line += w.GetTypeName() + " " + w.GetName();
		TextWidget text = TextWidget.Cast(w);
		if (text)
			line += " \"" + text.GetText() + "\"";

		EditBoxWidget edit = EditBoxWidget.Cast(w);
		if (edit)
			line += " [" + edit.GetText() + "]";

		if (!w.IsVisible())
			line += " (hidden)";

		if (!w.IsEnabled())
			line += " (disabled)";

		int handlers = w.GetNumHandlers();
		for (int h = 0; h < handlers; h++)
		{
			ScriptedWidgetEventHandler handler = w.GetHandler(h);
			if (handler)
				line += " <" + handler.ClassName() + ">";
		}

		m_sDump += line + "\n";
		m_iDumpLines++;
	}

	//------------------------------------------------------------------------------------------------
	protected void DumpTree(Widget w, int depth, bool all)
	{
		if (!w || m_iDumpLines >= MAX_UI_LINES)
			return;

		if (!all && !w.IsVisible())
			return;

		DumpLine(w, depth, all);
		Widget child = w.GetChildren();
		while (child)
		{
			DumpTree(child, depth + 1, all);
			child = child.GetSibling();
		}
	}

	//------------------------------------------------------------------------------------------------
	override JsonApiStruct GetResponse(JsonApiStruct request)
	{
		EMCP_WB_GameRequest req = EMCP_WB_GameRequest.Cast(request);
		EMCP_WB_GameResponse resp = new EMCP_WB_GameResponse();
		resp.status = "error";

		string detail;
		resp.mode = EMCP_WB_Util.DetectMode(detail);

		array<string> p = {};

		if (req.action == "screenshot")
		{
			if (req.data.IsEmpty())
			{
				resp.message = "screenshot needs a file path";
				return resp;
			}

			if (!System.MakeScreenshot(req.data))
			{
				resp.message = "MakeScreenshot returned false for " + req.data;
				return resp;
			}

			resp.status = "ok";
			resp.message = "Screenshot requested: " + req.data;
			return resp;
		}

		ArmaReforgerScripted game = GetGame();
		if (!game || !game.GetPlayerController() || !game.GetWorld())
		{
			resp.message = "The game is not running (" + detail + "): start play mode first";
			return resp;
		}

		BaseWorld world = game.GetWorld();
		MenuManager menus = game.GetMenuManager();
		WorkspaceWidget workspace = game.GetWorkspace();

		//--- UI: usable even while the player entity does not exist (menus before spawn)
		if (req.action == "menu")
		{
			req.data.Split(" ", p, true);
			string verb;
			if (p.Count() > 0)
				verb = p[0];

			if (verb == "close")
			{
				resp.count = menus.CloseAllMenus();
				resp.message = "Closed " + resp.count + " menu(s)";
				resp.status = "ok";
				return resp;
			}

			if (verb == "open" && p.Count() > 1)
			{
				int preset = typename.StringToEnum(ChimeraMenuPreset, p[1]);
				if (preset < 0)
				{
					resp.message = "Unknown ChimeraMenuPreset: " + p[1];
					return resp;
				}

				MenuBase opened = menus.OpenMenu(preset);
				if (!opened)
				{
					resp.message = "OpenMenu returned null for " + p[1];
					return resp;
				}

				resp.message = "Opened " + p[1] + " (" + opened.ClassName() + ")";
				resp.status = "ok";
				return resp;
			}

			MenuBase top = menus.GetTopMenu();
			if (top)
				resp.data = top.ClassName();

			resp.message = "anyMenuOpen=" + menus.IsAnyMenuOpen().ToString() + " dialog=" + menus.IsAnyDialogOpen().ToString();
			resp.status = "ok";
			return resp;
		}

		if (req.action == "ui")
		{
			req.data.Split(" ", p, true);
			bool all;
			string widgetName;
			foreach (string word : p)
			{
				if (word == "dump")
					continue;

				if (word == "all")
					all = true;
				else
					widgetName = word;
			}

			Widget root;
			if (!widgetName.IsEmpty())
			{
				if (widgetName == "workspace")
					root = workspace;
				else
					root = workspace.FindAnyWidget(widgetName);

				if (!root)
				{
					resp.message = "Widget not found: " + widgetName;
					return resp;
				}
			}
			else
			{
				MenuBase topMenu = menus.GetTopMenu();
				if (topMenu)
					root = topMenu.GetRootWidget();

				if (!root)
					root = workspace;
			}

			m_sDump = "";
			m_iDumpLines = 0;
			DumpTree(root, 0, all);
			resp.data = m_sDump;
			resp.count = m_iDumpLines;
			resp.message = "Widget tree of " + root.GetName() + ": " + m_iDumpLines + " lines";
			if (m_iDumpLines >= MAX_UI_LINES)
				resp.message += " (truncated)";

			m_sDump = "";
			resp.status = "ok";
			return resp;
		}

		if (req.action == "click")
		{
			Widget target = workspace.FindAnyWidget(req.data);
			if (!target)
			{
				resp.message = "Widget not found: " + req.data;
				return resp;
			}

			int handled;
			int targetHandlers = target.GetNumHandlers();
			for (int th = 0; th < targetHandlers; th++)
			{
				ScriptedWidgetEventHandler targetHandler = target.GetHandler(th);
				if (!targetHandler)
					continue;

				targetHandler.OnClick(target, 0, 0, 0);
				resp.data += targetHandler.ClassName() + " ";
				handled++;
			}

			// Menus that handle their own widgets get the click as the engine would deliver it
			MenuBase owner = menus.GetOwnerMenu(target);
			if (owner && handled == 0)
			{
				owner.OnClick(target, 0, 0, 0);
				resp.data += owner.ClassName() + " ";
				handled++;
			}

			resp.count = handled;
			resp.message = "Click sent to " + handled + " handler(s) of " + req.data;
			if (handled > 0)
				resp.status = "ok";

			return resp;
		}

		if (req.action == "time" || req.action == "weather")
		{
			ChimeraWorld chimeraWorld = ChimeraWorld.CastFrom(world);
			TimeAndWeatherManagerEntity weather;
			if (chimeraWorld)
				weather = chimeraWorld.GetTimeAndWeatherManager();

			if (!weather)
			{
				resp.message = "No TimeAndWeatherManager in this world";
				return resp;
			}

			if (req.action == "time")
			{
				if (!req.data.IsEmpty())
					weather.SetTimeOfTheDay(req.data.ToFloat(), true);

				resp.message = "Time of day: " + weather.GetTimeOfTheDay().ToString();
			}
			else
			{
				weather.ForceWeatherTo(true, req.data);
				resp.message = "Weather forced to " + req.data;
			}

			resp.status = "ok";
			return resp;
		}

		if (req.action == "cleanup")
		{
			int removed;
			foreach (EntityID spawnedId : s_aSpawned)
			{
				IEntity spawned = world.FindEntityByID(spawnedId);
				if (!spawned)
					continue;

				SCR_EntityHelper.DeleteEntityAndChildren(spawned);
				removed++;
			}

			s_aSpawned.Clear();
			resp.count = removed;
			resp.message = "Deleted " + removed + " spawned entities";
			resp.status = "ok";
			return resp;
		}

		//--- Everything below needs the player's entity
		IEntity player = game.GetPlayerController().GetControlledEntity();
		if (!player)
		{
			resp.message = "The player has no controlled entity (not spawned yet, or dead)";
			return resp;
		}

		vector origin = player.GetOrigin();

		if (req.action == "status")
		{
			string info = "pos " + EMCP_WB_Util.V(origin) + " | yaw " + Math.Round(player.GetYawPitchRoll()[0]).ToString();
			info += " | prefab " + PrefabOf(player);

			DamageManagerComponent damage = DamageManagerComponent.Cast(player.FindComponent(DamageManagerComponent));
			if (damage)
				info += " | health " + damage.GetHealthScaled().ToString();

			ChimeraWorld statusWorld = ChimeraWorld.CastFrom(world);
			if (statusWorld && statusWorld.GetTimeAndWeatherManager())
				info += " | time " + statusWorld.GetTimeAndWeatherManager().GetTimeOfTheDay().ToString();

			MenuBase statusMenu = menus.GetTopMenu();
			if (statusMenu)
				info += " | menu " + statusMenu.ClassName();

			info += " | players " + game.GetPlayerManager().GetPlayerCount();
			resp.data = info;
			resp.status = "ok";
			return resp;
		}

		if (req.action == "teleport")
		{
			array<string> halves = {};
			req.data.Split("|", halves, false);
			if (halves.Count() == 0)
			{
				resp.message = "teleport needs 'x z' or 'x y z'";
				return resp;
			}

			halves[0].Split(" ", p, true);
			vector to;
			if (p.Count() == 2)
			{
				to = Vector(p[0].ToFloat(), 0, p[1].ToFloat());
				to[1] = world.GetSurfaceY(to[0], to[2]);
			}
			else if (p.Count() >= 3)
			{
				to = Vector(p[0].ToFloat(), p[1].ToFloat(), p[2].ToFloat());
			}
			else
			{
				resp.message = "teleport needs 'x z' or 'x y z'";
				return resp;
			}

			if (!SCR_Global.TeleportLocalPlayer(to))
				player.SetOrigin(to);

			if (halves.Count() > 1)
				player.SetYawPitchRoll(Vector(halves[1].ToFloat(), 0, 0));

			resp.data = EMCP_WB_Util.V(to);
			resp.message = "Teleported to " + resp.data;
			resp.status = "ok";
			return resp;
		}

		if (req.action == "health")
		{
			SCR_DamageManagerComponent healthManager = SCR_DamageManagerComponent.GetDamageManager(player);
			if (!healthManager)
			{
				resp.message = "The player has no damage manager";
				return resp;
			}

			float wanted = req.data.ToFloat();
			if (req.data.IsEmpty() || wanted >= 1)
			{
				healthManager.FullHeal();
			}
			else
			{
				HitZone mainZone = healthManager.GetDefaultHitZone();
				if (mainZone)
					mainZone.SetHealthScaled(wanted);
			}

			resp.message = "Health: " + healthManager.GetHealthScaled().ToString();
			resp.status = "ok";
			return resp;
		}

		if (req.action == "give")
		{
			req.data.Split(" ", p, true);
			if (p.Count() == 0)
			{
				resp.message = "give needs 'prefab [count]'";
				return resp;
			}

			int amount = 1;
			if (p.Count() > 1)
				amount = p[1].ToInt();

			Resource itemResource = Resource.Load(p[0]);
			if (!itemResource || !itemResource.IsValid())
			{
				resp.message = "Prefab not found: " + p[0];
				return resp;
			}

			InventoryStorageManagerComponent inventory = InventoryStorageManagerComponent.Cast(player.FindComponent(InventoryStorageManagerComponent));
			if (!inventory)
			{
				resp.message = "The player has no inventory manager";
				return resp;
			}

			int given;
			for (int g = 0; g < amount; g++)
			{
				if (inventory.TrySpawnPrefabToStorage(p[0]))
					given++;
			}

			resp.count = given;
			resp.message = "Given " + given + " of " + amount + " x " + EMCP_WB_Util.ShortPrefab(p[0]);
			if (given > 0)
				resp.status = "ok";
			else
				resp.message += " (no room in the inventory?)";

			return resp;
		}

		if (req.action == "spawn")
		{
			req.data.Split("|", p, false);
			if (p.Count() == 0 || p[0].IsEmpty())
			{
				resp.message = "spawn needs 'prefab' or 'prefab|x|z|yaw|dy'";
				return resp;
			}

			Resource spawnResource = Resource.Load(p[0]);
			if (!spawnResource || !spawnResource.IsValid())
			{
				resp.message = "Prefab not found: " + p[0];
				return resp;
			}

			vector spawnAt;
			float spawnYaw = player.GetYawPitchRoll()[0];
			if (p.Count() >= 3)
			{
				spawnAt = Vector(p[1].ToFloat(), 0, p[2].ToFloat());
				if (p.Count() > 3)
					spawnYaw = p[3].ToFloat();
			}
			else
			{
				spawnAt = origin + player.GetTransformAxis(2) * 3;
			}

			spawnAt[1] = world.GetSurfaceY(spawnAt[0], spawnAt[2]);
			if (p.Count() > 4)
				spawnAt[1] = spawnAt[1] + p[4].ToFloat();

			EntitySpawnParams params = new EntitySpawnParams();
			params.TransformMode = ETransformMode.WORLD;
			Math3D.MatrixIdentity4(params.Transform);
			params.Transform[3] = spawnAt;
			IEntity spawnedEntity = game.SpawnEntityPrefab(spawnResource, world, params);
			if (!spawnedEntity)
			{
				resp.message = "SpawnEntityPrefab returned null for " + p[0];
				return resp;
			}

			spawnedEntity.SetYawPitchRoll(Vector(spawnYaw, 0, 0));
			s_aSpawned.Insert(spawnedEntity.GetID());
			resp.data = EMCP_WB_Util.V(spawnAt);
			resp.message = "Spawned " + EMCP_WB_Util.ShortPrefab(p[0]) + " at " + resp.data;
			resp.status = "ok";
			return resp;
		}

		if (req.action == "vehicle")
		{
			SCR_CompartmentAccessComponent access = SCR_CompartmentAccessComponent.Cast(player.FindComponent(SCR_CompartmentAccessComponent));
			if (!access)
			{
				resp.message = "The player has no compartment access component";
				return resp;
			}

			req.data.Split(" ", p, true);
			string vehicleVerb = "enter";
			if (p.Count() > 0)
				vehicleVerb = p[0];

			if (vehicleVerb == "exit")
			{
				if (!access.IsInCompartment())
				{
					resp.message = "The player is not in a vehicle";
					return resp;
				}

				if (!access.GetOutVehicle(EGetOutType.TELEPORT, -1, ECloseDoorAfterActions.INVALID, false))
				{
					resp.message = "GetOutVehicle refused";
					return resp;
				}

				resp.message = "Left the vehicle";
				resp.status = "ok";
				return resp;
			}

			// enter [filter] [driver|passenger|gunner]
			string vehicleFilter;
			ECompartmentType seatType = ECompartmentType.PILOT;
			for (int vi = 1; vi < p.Count(); vi++)
			{
				if (p[vi] == "driver")
					seatType = ECompartmentType.PILOT;
				else if (p[vi] == "passenger")
					seatType = ECompartmentType.CARGO;
				else if (p[vi] == "gunner")
					seatType = ECompartmentType.TURRET;
				else
					vehicleFilter = p[vi];
			}

			Collect(origin, 30, vehicleFilter, true);
			IEntity vehicle;
			foreach (IEntity candidate : m_aFound)
			{
				if (Vehicle.Cast(candidate))
				{
					vehicle = candidate;
					break;
				}
			}

			m_aFound.Clear();
			if (!vehicle)
			{
				resp.message = "No vehicle within 30 m matching '" + vehicleFilter + "'";
				return resp;
			}

			BaseCompartmentSlot seat = access.FindFreeCompartment(vehicle, seatType);
			if (!seat)
			{
				resp.message = "No free seat of that kind in " + PrefabOf(vehicle);
				return resp;
			}

			if (!access.GetInVehicle(vehicle, seat, true, -1, ECloseDoorAfterActions.INVALID, false))
			{
				resp.message = "GetInVehicle refused for " + PrefabOf(vehicle);
				return resp;
			}

			resp.data = PrefabOf(vehicle);
			resp.message = "Entered " + resp.data + " (" + vehicleVerb + ")";
			resp.status = "ok";
			return resp;
		}

		if (req.action == "nearby" || req.action == "actions" || req.action == "act")
		{
			float radius = 10;
			string entityFilter;
			string actionFilter;
			if (req.action == "act")
			{
				req.data.Split("|", p, false);
				if (p.Count() < 2)
				{
					resp.message = "act needs 'entityFilter|actionFilter'";
					return resp;
				}

				entityFilter = p[0];
				actionFilter = p[1];
				actionFilter.ToLower();
				if (p.Count() > 2)
					radius = p[2].ToFloat();
			}
			else
			{
				req.data.Split(" ", p, true);
				if (p.Count() > 0)
					radius = p[0].ToFloat();

				if (p.Count() > 1)
					entityFilter = p[1];
			}

			Collect(origin, radius, entityFilter, req.action == "nearby");

			int rows;
			array<BaseUserAction> userActions = {};
			foreach (IEntity near : m_aFound)
			{
				if (near == player || rows >= MAX_ROWS)
					continue;

				vector nearPos = near.GetOrigin();
				string head = PrefabOf(near) + "|" + near.GetName() + "|" + Round1(vector.Distance(origin, nearPos)).ToString();

				if (req.action == "nearby")
				{
					// prefab|name|distance|x y z
					resp.data += head + "|" + EMCP_WB_Util.V(nearPos) + "\n";
					rows++;
					continue;
				}

				BaseActionsManagerComponent manager = BaseActionsManagerComponent.Cast(near.FindComponent(BaseActionsManagerComponent));
				if (!manager)
					continue;

				userActions.Clear();
				manager.GetActionsList(userActions);
				foreach (BaseUserAction userAction : userActions)
				{
					if (!userAction)
						continue;

					string actionName = userAction.GetActionName();
					string actionLabel = actionName + " " + userAction.ClassName();
					if (req.action == "actions")
					{
						// prefab|name|distance|action name|action class|shown|performable
						string flags = userAction.CanBeShown(player).ToString() + "|" + userAction.CanBePerformed(player).ToString();
						resp.data += head + "|" + actionName + "|" + userAction.ClassName() + "|" + flags + "\n";
						rows++;
						continue;
					}

					actionLabel.ToLower();
					if (!actionLabel.Contains(actionFilter))
						continue;

					ScriptedUserAction scripted = ScriptedUserAction.Cast(userAction);
					if (!scripted)
					{
						resp.message = "Action '" + actionName + "' (" + userAction.ClassName() + ") is not a ScriptedUserAction: cannot be run from script";
						m_aFound.Clear();
						return resp;
					}

					if (!userAction.CanBePerformed(player))
					{
						resp.message = "Action '" + actionName + "' on " + head + " cannot be performed now (CanBePerformed is false)";
						m_aFound.Clear();
						return resp;
					}

					scripted.PerformAction(userAction.GetOwner(), player);
					resp.data = head + "|" + actionName + "|" + userAction.ClassName();
					resp.message = "Performed '" + actionName + "' on " + PrefabOf(near);
					resp.status = "ok";
					m_aFound.Clear();
					return resp;
				}
			}

			m_aFound.Clear();
			if (req.action == "act")
			{
				resp.message = "No action matching '" + actionFilter + "' on an entity matching '" + entityFilter + "' within " + radius.ToString() + " m";
				return resp;
			}

			resp.count = rows;
			resp.message = rows.ToString() + " row(s) within " + radius.ToString() + " m";
			resp.status = "ok";
			return resp;
		}

		resp.message = "Unknown action: " + req.action + ". Valid: status, teleport, give, spawn, cleanup, time, weather, health, vehicle, nearby, actions, act, menu, ui, click, screenshot";
		return resp;
	}
}
