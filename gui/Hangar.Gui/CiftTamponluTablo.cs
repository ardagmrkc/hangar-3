namespace Hangar.Gui;

/// <summary>5 Hz guncellenirken titremeyen DataGridView (cift tampon).</summary>
internal sealed class CiftTamponluTablo : DataGridView
{
    public CiftTamponluTablo()
    {
        DoubleBuffered = true;
    }
}
