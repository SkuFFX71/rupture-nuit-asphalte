"""Build the local ground mask and optimize the ambientCG JPG archives for Rupture."""

from argparse import ArgumentParser
from io import BytesIO
from json import loads
from pathlib import Path
from zipfile import ZipFile

from PIL import Image, ImageDraw, ImageFilter, ImageOps


# Metres in tile 0_-6, with z increasing northwards. The aerial image
# supplies the outline, including the opening to the street and the parking bay.
LAWN = [
    (3397, 6167), (3401, 6171), (3410, 6171), (3415, 6172), (3426, 6170),
    (3436, 6169), (3444, 6167), (3448, 6163), (3446, 6156), (3447, 6142),
    (3446, 6133), (3437, 6131), (3429, 6135), (3416, 6137), (3406, 6137),
    (3401, 6142), (3403, 6154), (3400, 6159),
]
DRIVEWAY = [
    (3409.9, 6171.7), (3413.0, 6172.0), (3418.2, 6171.5),
    (3417.5, 6166.8), (3416.5, 6160.1), (3415.8, 6156.4), (3415.6, 6151.7),
    (3414.7, 6147.0), (3415.0, 6142.6), (3415.8, 6138.3), (3412.2, 6138.0),
    (3410.0, 6139.7), (3409.8, 6144.0), (3410.3, 6149.2), (3410.6, 6155.3),
    (3411.0, 6161.8), (3411.0, 6166.3),
]


def build_mask(out: Path, garden: dict) -> None:
    x0, z0, x1, z1 = garden['bounds']
    density = 8
    size = ((x1 - x0) * density, (z1 - z0) * density)

    def coverage(polygon, blur):
        image = Image.new('L', size)
        ImageDraw.Draw(image).polygon([((x-x0)*density, (z1-z)*density) for x, z in polygon], fill=255)
        return image.filter(ImageFilter.GaussianBlur(blur * density))

    # Soft contact occlusion around trunks and under the porch.
    shade = Image.new('L', size)
    draw = ImageDraw.Draw(shade)
    for x, z, height, kind in garden['trees']:
        u, v = (x-x0)*density, (z1-z)*density
        radius = height * (.36 if kind == 'apple' else .31) * density
        draw.ellipse((u-radius, v-radius*.7, u+radius, v+radius*.7), fill=220)
    porch = [(3414.8, 6155.5), (3428.9, 6154.2), (3428.6, 6151.6), (3414.8, 6152.0)]
    draw.polygon([((x-x0)*density, (z1-z)*density) for x, z in porch], fill=245)
    shade = shade.filter(ImageFilter.GaussianBlur(.58*density))
    mask = Image.merge('RGB', (coverage(LAWN, 1.05), coverage(DRIVEWAY, .16), shade))
    mask.save(out / 'garden-mask.webp', lossless=True)


def build_material(archive: Path, name: str, out: Path) -> None:
    with ZipFile(archive) as source:
        def read_map(suffix):
            filename = next(path for path in source.namelist() if path.endswith(f'_{suffix}.jpg'))
            with Image.open(BytesIO(source.read(filename))) as image:
                return image.convert('RGB').resize((512, 512), Image.Resampling.LANCZOS)

        color = read_map('Color')
        if name == 'gravel':
            color = Image.blend(color, ImageOps.colorize(ImageOps.grayscale(color), '#67533e', '#fff1d6'), .36)
        color.save(out / f'{name}-color.webp', quality=88, method=6)
        read_map('NormalGL').save(out / f'{name}-normal.webp', quality=94, method=6)


if __name__ == '__main__':
    parser = ArgumentParser(description=__doc__)
    parser.add_argument('gravel', type=Path, help='Gravel022_1K-JPG.zip')
    parser.add_argument('grass', type=Path, help='Grass005_1K-JPG.zip')
    parser.add_argument('out', type=Path)
    args = parser.parse_args()
    args.out.mkdir(parents=True, exist_ok=True)
    config = Path(__file__).resolve().parents[1] / 'bfc/data/manifest.json'
    garden = loads(config.read_text(encoding='utf-8'))['localGround']['0_-6']['garden']
    build_mask(args.out, garden)
    build_material(args.gravel, 'gravel', args.out)
    build_material(args.grass, 'grass', args.out)
