namespace Hobi.Scripting;

public static class Scene
{
    private static string? _currentPath;
    private static bool _loaded;
    private static bool _loading;
    private static string _lastError = string.Empty;

    public static string? CurrentPath
    {
        get
        {
            if (Bootstrap.TryGetSceneStatus(out _, out _, out var path, out _))
            {
                return string.IsNullOrEmpty(path) ? null : path;
            }
            return _currentPath;
        }
    }

    public static bool IsLoaded
    {
        get
        {
            if (Bootstrap.TryGetSceneStatus(out var loaded, out _, out _, out _))
            {
                return loaded;
            }
            return _loaded;
        }
    }

    public static bool IsLoading
    {
        get
        {
            if (Bootstrap.TryGetSceneStatus(out _, out var loading, out _, out _))
            {
                return loading;
            }
            return _loading;
        }
    }

    public static string LastError
    {
        get
        {
            if (Bootstrap.TryGetSceneStatus(out _, out _, out _, out var error))
            {
                return error;
            }
            return _lastError;
        }
    }

    public static bool Load(string path)
    {
        if (string.IsNullOrEmpty(path))
        {
            return false;
        }
        var request = Bootstrap.RequestScene(0, path);
        if (request < 0)
        {
            return false;
        }
        if (request > 0)
        {
            _currentPath = path;
            _loading = true;
            _lastError = string.Empty;
            return true;
        }

        var loaded = Bootstrap.LoadScene(path);
        if (loaded)
        {
            _currentPath = path;
            _loaded = true;
            _loading = false;
            _lastError = string.Empty;
        }
        return loaded;
    }

    public static bool Reload()
    {
        var path = CurrentPath;
        if (string.IsNullOrEmpty(path))
        {
            return false;
        }
        var request = Bootstrap.RequestScene(1, path);
        if (request < 0)
        {
            return false;
        }
        if (request > 0)
        {
            _loading = true;
            _lastError = string.Empty;
            return true;
        }
        return Load(path);
    }

    public static bool Save(string? path = null)
    {
        return Bootstrap.SaveScene(path);
    }

    public static bool Unload()
    {
        if (Bootstrap.RequestScene(2, null) <= 0)
        {
            return false;
        }
        _loading = true;
        _lastError = string.Empty;
        return true;
    }
}
