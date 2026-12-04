using System.Numerics;
using Hobi.Scripting;

namespace CSharpSlice;

public sealed class SliceGameScript : ScriptBehaviour
{
    private const string HudRml = """
<rml>
<head>
<style>
body { font-family: SegoeUI; font-size: 16px; color: #f4f7fb; }
#hud { position: absolute; left: 24px; top: 24px; padding: 12px; background: #101820; }
#title { display: block; font-size: 22px; }
#status { display: block; color: #8fd0ff; }
#reload { margin-top: 8px; }
</style>
</head>
<body>
<div id="hud">
  <div id="title">C# Slice</div>
  <div id="status">loading</div>
  <button id="reload">Reload scene</button>
</div>
</body>
</rml>
""";

    private UiDocument _hud;
    private float _verticalVelocity;
    private bool _grounded = true;
    private bool _animationChecked;

    public override void OnCreate()
    {
        _hud = Ui.LoadDocumentFromMemory(HudRml, "slice-hud.rml");
        if (_hud.IsValid)
        {
            _hud.OnClick("reload", () => Scene.Reload());
        }
    }

    public override void OnUpdate(float deltaSeconds)
    {
        if (!_animationChecked)
        {
            _animationChecked = true;
            if (Animator.Has(Entity))
            {
                _ = Animator.Play(Entity, 0, 0.2F);
            }
        }
        var move = Input.GetAxis2D("Move");
        if (Entity.TryGetTransform(out var position, out var rotation, out var scale))
        {
            position += new Vector3(move.X, 0.0F, move.Y) * (3.0F * deltaSeconds);
            if (Input.GetButtonDown("Jump") && _grounded)
            {
                _verticalVelocity = 5.0F;
                _grounded = false;
            }
            if (!_grounded)
            {
                _verticalVelocity -= 12.0F * deltaSeconds;
                position.Y += _verticalVelocity * deltaSeconds;
                if (position.Y <= 0.0F)
                {
                    position.Y = 0.0F;
                    _verticalVelocity = 0.0F;
                    _grounded = true;
                }
            }
            _ = Entity.SetTransform(position, rotation, scale);
        }

        if (Input.GetKeyDown(KeyCode.R))
        {
            _ = Scene.Reload();
        }

        if (_hud.IsValid)
        {
            _hud.SetText("status",
                $"pos=({Entity.Position.X:0.0},{Entity.Position.Y:0.0},{Entity.Position.Z:0.0}) " +
                $"locale={L10n.Locale}");
        }
    }

    public override void OnDestroy()
    {
        if (_hud.IsValid)
        {
            Ui.UnloadDocument(_hud);
        }
    }
}
