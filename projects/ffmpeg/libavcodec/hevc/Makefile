clean::
	$(RM) $(CLEANSUFFIXES:%=libavcodec/hevc/%)

OBJS-$(CONFIG_HEVC_DECODER) += \
    hevc/cabac.o               \
    hevc/data.o                \
    hevc/dsp.o                 \
    hevc/filter.o              \
    hevc/hevcdec.o             \
    hevc/mvs.o                 \
    hevc/pred.o                \
    hevc/refs.o                \

OBJS-$(CONFIG_HEVC_PARSER) += \
    hevc/parser.o             \


OBJS-$(CONFIG_HEVCPARSE) += \
    hevc/data.o             \
    hevc/parse.o            \
    hevc/ps.o               \


OBJS-$(CONFIG_HEVC_SEI) +=  \
    hevc/sei.o              \

# Changed in December 2026 to run Stremio on the Switch 2: pictures of 9 and 12 bits have no other fast code for this.
$(SUBDIR)hevc/pred.o: CFLAGS += -ftree-vectorize
