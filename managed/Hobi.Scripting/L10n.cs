namespace Hobi.Scripting;

public static class L10n
{
    private const uint LocaleOperation = 0;
    private const uint SetLocaleOperation = 1;
    private const uint TranslateOperation = 2;

    public static string Locale => Bootstrap.L10nOp(LocaleOperation, string.Empty);

    public static bool SetLocale(string locale)
    {
        if (string.IsNullOrEmpty(locale))
        {
            return false;
        }
        return Bootstrap.L10nOp(SetLocaleOperation, locale).Length > 0;
    }

    public static string Translate(string key) =>
        Bootstrap.L10nOp(TranslateOperation, key ?? string.Empty);
}
